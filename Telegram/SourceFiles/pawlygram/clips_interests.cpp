// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_interests.h"
#include "pawlygram/clips_topics_data.h"

#include <QtCore/QElapsedTimer>
#include <QtCore/QJsonDocument>
#include <QtCore/QRegularExpression>
#include <QtCore/QTimer>
#include <QtCore/QUrlQuery>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>
#include <algorithm>
#include <cmath>

namespace Pawlygram::Clips {
namespace {
constexpr auto kPageLimit = 12 * 1024 * 1024;
constexpr auto kItems = 500;
} // namespace

QByteArray EncodeInterests(const InterestWeights &weights) {
	QJsonObject topics;
	for (const auto &[id,w] : weights) {
		if (!id || !std::isfinite(w) || std::abs(w)>12.) return {};
		topics.insert(QString::number(id),w);
	}
	return QJsonDocument(QJsonObject{
		{QStringLiteral("version"),1},
		{QStringLiteral("taxonomy"),QStringLiteral("pawlygram-v3")},
		{QStringLiteral("topics"),topics}
	}).toJson(QJsonDocument::Indented);
}

std::optional<InterestWeights> DecodeInterests(const QByteArray &bytes,const TopicRules &rules) {
	if (bytes.isEmpty() || bytes.size()>kInterestFileLimit) return {};
	const auto root=QJsonDocument::fromJson(bytes).object();
	const auto raw=root.value(QStringLiteral("topics"));
	if (root.value(QStringLiteral("version")).toInt(-1)!=1
		|| root.value(QStringLiteral("taxonomy")).toString()!=QStringLiteral("pawlygram-v3")
		|| !raw.isObject()) return {};
	const auto obj=raw.toObject();
	if (obj.isEmpty() || size_t(obj.size())>rules.names().size()+std::size(TopicData::Aliases)) return {};
	static const auto aliases=std::map<uint16_t,uint16_t>(std::begin(TopicData::Aliases),std::end(TopicData::Aliases));
	InterestWeights result;
	for (auto i=obj.begin();i!=obj.end();++i) {
		bool ok=false;
		const auto id=i.key().toUShort(&ok);
		const auto w=i.value().toDouble();
		if (!ok||!id||QString::number(id)!=i.key()||!i.value().isDouble()||!std::isfinite(w)||std::abs(w)>12.)return {};
		auto alias=aliases.find(id);
		if (!rules.names().contains(id) && (alias==aliases.end()||!rules.names().contains(alias->second))) return {};
		result[id]=w;
	}
	for (const auto &[old,id]:aliases) {
		auto it=result.find(old);
		if(it==result.end()||rules.names().contains(old)||!rules.names().contains(id)) continue;
		const auto w=it->second;
		result.erase(it);
		if(std::abs(w)>std::abs(result.contains(id)?result.at(id):0.)) result[id]=w;
	}
	return result;
}

QString RepostHandle(QString input) {
	input=input.trimmed();
	if(input.contains(QLatin1Char('/'))) {
		if(!input.contains(QStringLiteral("://")))input.prepend(QStringLiteral("https://"));
		const auto url=QUrl(input,QUrl::StrictMode);
		const auto h=url.host();
		if(!url.isValid()||url.scheme()!=QStringLiteral("https")||url.authority(QUrl::FullyEncoded).contains(QLatin1Char('@'))
			||url.authority(QUrl::FullyEncoded).contains(QLatin1Char(':'))
			||(h!=QStringLiteral("tiktok.com")&&h!=QStringLiteral("www.tiktok.com")&&h!=QStringLiteral("m.tiktok.com"))
			||!url.path().startsWith(QStringLiteral("/@")))return {};
		input=url.path().mid(1);
		if(input.endsWith(QLatin1Char('/')))input.chop(1);
	}
	if(input.startsWith(QLatin1Char('@'))) input.remove(0,1);
	static const QRegularExpression Pattern(QStringLiteral(R"(\A[a-zA-Z0-9_.]{1,64}\z)"));
	return Pattern.match(input).hasMatch()&&!input.endsWith(QLatin1Char('.'))?input.toLower():QString();
}

QString PublicRepostKey(const QByteArray &html,const QString &handle) {
	if(html.isEmpty()||html.size()>kPageLimit||!html.isValidUtf8())return {};
	const auto marker=html.indexOf("id=\"__UNIVERSAL_DATA_FOR_REHYDRATION__\"");
	if(marker<0)return {};
	const auto open=html.indexOf('>',marker),end=html.indexOf("</script>",open+1);
	if(open<0||end<=open)return {};
	const auto user=QJsonDocument::fromJson(html.mid(open+1,end-open-1)).object()
		.value(QStringLiteral("__DEFAULT_SCOPE__")).toObject().value(QStringLiteral("webapp.user-detail")).toObject()
		.value(QStringLiteral("userInfo")).toObject().value(QStringLiteral("user")).toObject();
	const auto privacy=user.value(QStringLiteral("privateAccount"));
	if(user.value(QStringLiteral("uniqueId")).toString().toLower()!=handle||!privacy.isBool()||privacy.toBool())return {};
	const auto key=user.value(QStringLiteral("secUid")).toString();
	return key.size()<=1024?key:QString();
}
std::optional<GuestPage> ReadGuestPage(const QByteArray &bytes) {
	if(bytes.isEmpty()||bytes.size()>kPageLimit)return {};
	const auto root=QJsonDocument::fromJson(bytes).object();
	auto status=root.value(QStringLiteral("statusCode"));
	if(status.isUndefined()||status.isNull())status=root.value(QStringLiteral("status_code"));
	const auto more=root.value(QStringLiteral("hasMore"));
	if(!status.isDouble()||status.toInt(-1)!=0||!more.isBool())return {};
	GuestPage result;
	result.more=more.toBool();
	auto cursor=root.value(QStringLiteral("cursor"));
	if(cursor.isString())result.cursor=cursor.toString();
	else if(cursor.isDouble()&&cursor.toInteger(-1)>=0)result.cursor=QString::number(cursor.toInteger());
	if(result.cursor.size()>128)return {};
	const auto list=root.value(QStringLiteral("itemList")).toArray();
	for(qsizetype i=0;i<std::min<qsizetype>(100,list.size());++i) if(list[i].isObject())result.items.push_back(list[i]);
	return result;
}
namespace {
class Guest final : public QObject {
public:
	Guest(QObject *context,std::function<void(int,int,int)> progress,std::function<void(RepostError,RepostSummary)> done)
	: QObject(context),_network(this),_rules(CurrentTopicRules()),_progress(std::move(progress)),_done(std::move(done)) {
		_clock.start();
	}
	void start(const QString &input) {
		_handle=RepostHandle(input);
		if(_handle.isEmpty()){QTimer::singleShot(0,this,[this]{finish(RepostError::Profile);});return;}
		_profile=QUrl(QStringLiteral("https://www.tiktok.com/@")+_handle);
		get(_profile,true);
	}
private:
	void finish(RepostError error) {
		auto callback=std::move(_done);
		// A consumer can synchronously close its window from this callback.
		// Do not destroy QNetworkReply while its finished signal is on the stack.
		setParent(nullptr);
		deleteLater();
		if(callback)callback(error,error==RepostError::None?std::move(_summary):RepostSummary());
	}
	void readCursor(const QString &cursor) {
		if(cursor.isEmpty()||cursor.size()>128||_cursors.size()>=40||!_cursors.insert(cursor).second){finish(RepostError::Incomplete);return;}
		QUrl url(QStringLiteral("https://www.tiktok.com/api/repost/item_list/"));
		QUrlQuery q;
		q.addQueryItem(QStringLiteral("aid"),QStringLiteral("1988")); q.addQueryItem(QStringLiteral("secUid"),_key);
		q.addQueryItem(QStringLiteral("count"),QStringLiteral("30")); q.addQueryItem(QStringLiteral("cursor"),cursor);
		url.setQuery(q);
		get(url,false);
	}
	void get(const QUrl &url,bool profile) {
		QNetworkRequest req(url);
		req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
		req.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
		req.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
		req.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,QNetworkRequest::Manual);
		req.setAttribute(QNetworkRequest::CacheLoadControlAttribute,QNetworkRequest::AlwaysNetwork);
		req.setAttribute(QNetworkRequest::CacheSaveControlAttribute,false);
		req.setTransferTimeout(18000);
		if(!profile)req.setRawHeader("Referer",_profile.toEncoded());
		auto reply=_network.get(req);
		reply->setReadBufferSize(65536);
		_bytes.clear();
		auto timer=new QTimer(reply);timer->setSingleShot(true);
		connect(timer,&QTimer::timeout,reply,&QNetworkReply::abort);timer->start(35000);
		const auto receive=[this,reply] {
			while(reply->isOpen()&&reply->bytesAvailable()>0&&_bytes.size()<=kPageLimit){
				auto chunk=reply->read(std::min<qsizetype>(65536,kPageLimit+1-_bytes.size()));
				if(chunk.isEmpty())break;
				_bytes+=chunk;
				if(_bytes.size()>kPageLimit){reply->abort();break;}
			}
		};
		connect(reply,&QNetworkReply::readyRead,this,receive);
		connect(reply,&QNetworkReply::finished,this,[=,this]{
			timer->stop();receive();reply->deleteLater();
			if(reply->error()!=QNetworkReply::NoError||reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()!=200
				||_bytes.isEmpty()||_bytes.size()>kPageLimit){finish(_summary.count()?RepostError::Incomplete:RepostError::Unavailable);return;}
			if(profile){
				_key=PublicRepostKey(_bytes,_handle);_bytes.clear();
				if(_key.isEmpty()){finish(RepostError::Profile);return;}
				readCursor(QStringLiteral("0"));
			}else{
				auto page=ReadGuestPage(_bytes);_bytes.clear();
				if(!page){finish(RepostError::Unavailable);return;}
				_page=std::move(*page);_position=0;analyzeChunk();
			}
		});
	}
	void analyzeChunk() {
		// Yield between items; large analyses must leave Cancel and window events live.
		if(_position<_page.items.size()&&_summary.count()<kItems){
			_summary.analyze(_page.items[_position++].toObject(),_rules);
			QTimer::singleShot(0,this,[this]{analyzeChunk();});
			return;
		}
		_page.items={};
		const int count=_summary.count();
		if(!_page.more||count>=kItems){finish(_summary.matched?RepostError::None:RepostError::Empty);return;}
		const auto next=_page.cursor;
		const auto eta=count?int(std::ceil(_clock.elapsed()/1000.*(kItems-count)/count)):0;
		QTimer::singleShot(600,this,[this,next]{readCursor(next);});
		if(_progress)_progress(count,_summary.matched,eta);
	}
	QNetworkAccessManager _network;
	TopicRules _rules;
	QElapsedTimer _clock;
	std::function<void(int,int,int)> _progress;
	std::function<void(RepostError,RepostSummary)> _done;
	std::set<QString> _cursors;
	RepostSummary _summary;
	GuestPage _page;
	QUrl _profile;
	QString _handle,_key;
	QByteArray _bytes;
	qsizetype _position=0;
};
} // namespace
void AnalyzeReposts(const QString &input,QObject *context,std::function<void(int,int,int)> progress,
	std::function<void(RepostError,RepostSummary)> done) {
	if(context&&done)(new Guest(context,std::move(progress),std::move(done)))->start(input);
}
} // namespace Pawlygram::Clips
