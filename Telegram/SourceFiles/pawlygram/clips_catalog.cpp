// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_catalog.h"
#include "pawlygram/clips_domain.h"
#include "pawlygram/clips_index.h"
#include "pawlygram/clips_journal.h"
#include "pawlygram/clips_telegram.h"
#include "pawlygram/clips_topics.h"
#include "data/data_channel.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_file_origin.h"
#include "data/data_media_types.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "lang/lang_instance.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "mtproto/sender.h"
#include "storage/file_download.h"
#include <QtCore/QDateTime>
#include <QtCore/QCryptographicHash>
#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtCore/QSet>
#include <QtCore/QTimer>
#include <algorithm>
#include <cmath>
#include <limits>

namespace Pawlygram::Clips {
namespace {
// This number describes the PawlyGram-iOS protocol revision used by this port,
// not the unrelated upstream Telegram Desktop AppVersion.
constexpr int kPortProtocolBuild = 3812;
constexpr auto kManifestMax = 4 * 1024 * 1024;
constexpr auto kRankStateKey = u"rankV1";
constexpr auto kControlRevision = u"indexRevisionV1";
QString Local(const char *en, const char *ru) { return QString::fromUtf8(Lang::GetInstance().id().startsWith(u"ru") ? ru : en); }
QString Failure() { return Local("The verified Clips catalog is unavailable. Try again.", "Проверенный каталог клипов недоступен. Попробуйте ещё раз."); }
double Now() { return QDateTime::currentMSecsSinceEpoch() / 1000.; }
QJsonObject Library(Main::Session &session) { return QJsonDocument::fromJson(session.settings().clipsLibrary()).object(); }
void Save(Main::Session &session,QJsonObject value) {
	session.settings().setClipsLibrary(QJsonDocument(value).toJson(QJsonDocument::Compact));
	session.saveSettingsDelayed();
}
ClipId Id(const QJsonValue &value) { return value.toString().toULongLong(); }
QJsonObject Topics(const TopicWeights &weights) { QJsonObject result; for (const auto &[id,w]:weights) if(std::isfinite(w)) result.insert(QString::number(id),w);return result; }
TopicWeights ParseTopics(const QJsonValue &value) {
	TopicWeights result;const auto o=value.toObject();if(o.size()>4096)return result;
	for(auto i=o.begin();i!=o.end();++i){bool ok=false;const auto id=i.key().toUShort(&ok);const auto w=i.value().toDouble();if(ok&&id&&i.value().isDouble()&&std::isfinite(w))result[id]=w;}return result;
}
RankHistory LoadHistory(Main::Session &session) {
	RankHistory h;const auto o=Library(session).value(QString(kRankStateKey)).toObject();
	const auto events=o.value(u"events"_q).toObject();
	if(events.size()<=12000)for(auto i=events.begin();i!=events.end();++i){bool ok=false;const auto id=i.key().toULongLong(&ok);if(!ok||!id)continue;const auto v=i.value().toObject();
		HistoryEvent e;e.at=v.value(u"at"_q).toDouble();if(!std::isfinite(e.at)||e.at<0)continue;e.watched=std::clamp(v.value(u"watched"_q).toInt(),-8,8);e.mark=std::clamp(v.value(u"mark"_q).toInt(),-1,1);
		e.seen=v.value(u"seen"_q).toBool();e.replayable=v.value(u"replayable"_q).toBool();e.liked=v.value(u"liked"_q).toBool();e.commented=v.value(u"commented"_q).toBool();e.shared=v.value(u"shared"_q).toBool();
		e.earlierViews=std::max(0,v.value(u"earlierViews"_q).toInt());e.earlierFinishes=std::max(0,v.value(u"earlierFinishes"_q).toInt());e.earlierSkips=std::max(0,v.value(u"earlierSkips"_q).toInt());
		if(v.contains(u"features"_q))e.features=ParseTopics(v.value(u"features"_q));if(auto n=Id(v.value(u"author"_q)))e.author=n;if(auto n=Id(v.value(u"sound"_q)))e.sound=n;
		if(v.contains(u"photo"_q))e.photo=v.value(u"photo"_q).toBool();if(v.contains(u"slides"_q))e.slides=v.value(u"slides"_q).toInt();if(v.contains(u"totalSlides"_q))e.totalSlides=v.value(u"totalSlides"_q).toInt();if(v.contains(u"seconds"_q))e.seconds=std::max(0.,v.value(u"seconds"_q).toDouble());h.events.emplace(id,std::move(e));
	}
	for(const auto &v:o.value(u"recent"_q).toArray())if(auto id=Id(v))h.noteDisplay(id);
	h.adjustments=ParseTopics(o.value(u"adjustments"_q));h.imported=ParseTopics(o.value(u"imported"_q));h.importedAt=o.value(u"importedAt"_q).toDouble();
	for(const auto &v:o.value(u"hiddenTags"_q).toArray())if(const auto id=v.toInt();id>0&&id<=65535)h.hiddenTags.insert(TopicId(id));
	for(const auto &v:o.value(u"hiddenAuthors"_q).toArray())if(auto id=Id(v))h.hiddenAuthors.insert(id);
	const auto names=o.value(u"authorNames"_q).toObject();for(auto i=names.begin();i!=names.end();++i)if(auto id=i.key().toULongLong())h.authorNames[id]=i.value().toString().left(256).toStdString();
	return h;
}
void SaveHistory(Main::Session &session,const RankHistory &h) {
	QJsonObject events;
	for(const auto &[id,e]:h.events){QJsonObject v={{u"at"_q,e.at},{u"watched"_q,e.watched},{u"mark"_q,e.mark},{u"seen"_q,e.seen},{u"replayable"_q,e.replayable},{u"liked"_q,e.liked},{u"commented"_q,e.commented},{u"shared"_q,e.shared},{u"earlierViews"_q,e.earlierViews},{u"earlierFinishes"_q,e.earlierFinishes},{u"earlierSkips"_q,e.earlierSkips}};
		if(e.features)v.insert(u"features"_q,Topics(*e.features));if(e.author)v.insert(u"author"_q,QString::number(*e.author));if(e.sound)v.insert(u"sound"_q,QString::number(*e.sound));if(e.photo)v.insert(u"photo"_q,*e.photo);if(e.slides)v.insert(u"slides"_q,*e.slides);if(e.totalSlides)v.insert(u"totalSlides"_q,*e.totalSlides);if(e.seconds)v.insert(u"seconds"_q,*e.seconds);events.insert(QString::number(id),v);
	}
	QJsonArray recent, hiddenTags, hiddenAuthors;for(auto id:h.recentDisplays)recent.append(QString::number(id));for(auto id:h.hiddenTags)hiddenTags.append(int(id));for(auto id:h.hiddenAuthors)hiddenAuthors.append(QString::number(id));
	QJsonObject names;for(const auto &[id,name]:h.authorNames)names.insert(QString::number(id),QString::fromStdString(name));
	auto library=Library(session);library.insert(QString(kRankStateKey),QJsonObject{{u"events"_q,events},{u"recent"_q,recent},{u"adjustments"_q,Topics(h.adjustments)},{u"imported"_q,Topics(h.imported)},{u"importedAt"_q,h.importedAt},{u"hiddenTags"_q,hiddenTags},{u"hiddenAuthors"_q,hiddenAuthors},{u"authorNames"_q,names}});Save(session,std::move(library));
}
std::optional<QList<HistoryItem*>> Accept(Main::Session &session,const MTPmessages_Messages &messages,ChannelData *peer){
	QList<HistoryItem*> result;
	bool malformed = false;
	std::set<int> seen;
	messages.match([](const MTPDmessages_messagesNotModified&) {}, [&](const auto &data) {
		session.data().processUsers(data.vusers());
		session.data().processChats(data.vchats());
		for (const auto &message : data.vmessages().v) {
			if (message.type() != mtpc_message) continue;
			const auto &raw = message.c_message();
			const auto mid = raw.vid().v;
			if (peerFromMTP(raw.vpeer_id()) != peer->id || mid <= 0 || !seen.insert(mid).second) { malformed = true; continue; }
			// addNewMessage(Existing) may return an old cached item unchanged.
			// Refresh from the actual authenticated response, never trust the
			// cached caption or attachment to keep a kill switch enabled.
			if (session.data().message(peer->id, mid)) session.data().updateEditedMessage(message);
			const auto item = session.data().addNewMessage(message, MessageFlags(), NewMessageType::Existing);
			if (!item || item->history()->peer != peer || item->id != mid || item->originalText().text != qs(raw.vmessage())) { malformed = true; continue; }
			const auto rawMedia = raw.vmedia();
			const auto media = item->media();
			const auto cachedDocument = media ? media->document() : nullptr;
			if (rawMedia && rawMedia->type() == mtpc_messageMediaDocument) {
				const auto value = rawMedia->c_messageMediaDocument().vdocument();
				if (!value || value->type() != mtpc_document || !cachedDocument) { malformed = true; continue; }
				const auto &document = value->c_document();
				QString filename;
				for (const auto &attribute : document.vattributes().v) if (attribute.type() == mtpc_documentAttributeFilename) filename=qs(attribute.c_documentAttributeFilename().vfile_name());
				if (cachedDocument->id != document.vid().v || cachedDocument->size != document.vsize().v || cachedDocument->filename() != filename) { malformed = true; continue; }
			} else if (cachedDocument) { malformed = true; continue; }
			result.push_back(item);
		}
	});
	if (malformed) return std::nullopt;
	std::sort(result.begin(),result.end(),[](auto a,auto b){return a->id>b->id;});return result;
}
DocumentData *File(HistoryItem *item){const auto media=item?item->media():nullptr;return media?media->document():nullptr;}
std::map<Main::Session*,std::weak_ptr<Ranker>> ActiveRankers;
std::shared_ptr<Ranker> MakeRanker(const Snapshot &snapshot){
	std::vector<RankTag> tags;tags.reserve(snapshot.tags.size());for(const auto &tag:snapshot.tags)tags.push_back({tag.id,tag.kind.toStdString(),tag.parents,tag.needs,tag.tier});
	std::vector<RankRow> rows;rows.reserve(snapshot.rows.size());for(const auto &row:snapshot.rows)rows.push_back({row.mid,row.tiktokId,row.author,row.sound,row.tags,row.created,row.day,row.popularity,row.language,row.flags});
	return std::make_shared<Ranker>(std::move(tags),std::move(rows));
}
} // namespace

struct CatalogSession::Impl final : QObject {
	explicit Impl(not_null<Main::Session*> s):session(*s),api(&session.mtp()),history(LoadHistory(session)),rng(std::random_device{}()){
		deadline.setSingleShot(true);connect(&deadline,&QTimer::timeout,this,[this]{transientFailure();});
		poll.setInterval(100);connect(&poll,&QTimer::timeout,this,[this]{readBytes();});
	}
	Main::Session &session;
	MTP::Sender api;
	QTimer deadline,poll;
	ChannelData *peer=nullptr;
	std::optional<Control> control;
	std::optional<Directory> directory;
	std::vector<IndexPart> parts;
	IndexPart currentPart;
	std::size_t partIndex=0;
	std::shared_ptr<Ranker> ranker;
	std::set<ClipId> reserved;
	std::vector<ClipId> previous;
	std::optional<RankScope> scope;
	std::map<ClipId,RankRow> served;
	std::map<ClipId,TopicWeights> servedWeights;
	std::map<ClipId,RankPick> reasons;
	RankHistory history;
	std::mt19937_64 rng;
	std::function<void(bool,QString)> checked;
	std::function<void(QList<QPair<int,QString>>,bool,QString)> loaded;
	std::function<void(QByteArray)> downloaded;
	std::shared_ptr<Data::DocumentMedia> view;
	DocumentData *doc=nullptr;
	qint64 expected=0;
	int generation=0;
	bool allowed=false;
	bool legacy=false;
	double verifiedAt=0.;
	QByteArray manifestDigest;
	bool active() const { return bool(checked)||bool(loaded); }
	bool consent() const {const auto o=Library(session);const auto at=o.value(u"v1Checked"_q).toInteger();const auto age=QDateTime::currentSecsSinceEpoch()-at;return o.value(u"v1Receipt"_q).toInt()>0&&age>=0&&age<86400;}
	bool freshGate() const { return allowed && CatalogAllowPublicPreview(session); }
	void clearDownload(){poll.stop();downloaded={};view.reset();doc=nullptr;expected=0;}
	void abort(QString why) {
		NoteJournal(session,JournalEvent::CatalogFailed);
		++generation; deadline.stop(); clearDownload();
		// A failed part must never fall back to unverified posts. A verified
		// control can still permit the independent Friends / Liked tabs.
		if (checked || !consent()) {
			allowed = false;
			auto library = Library(session);
			library.remove(u"catalogAllowedV1"_q);library.remove(u"catalogVerifiedV1"_q);
			library.remove(u"sponsorsV1"_q);library.remove(u"sponsorsCheckedV1"_q);
			session.settings().setClipSponsors({},0); Save(session,std::move(library));
		}
		if (loaded) ranker.reset();
		auto check=std::move(checked);auto load=std::move(loaded);checked={};loaded={};
		if(check)check(false,why);if(load)load({},false,why);
	}
	void transientFailure() {
		if (checked && allowed && consent() && control && directory
				&& control->toleratesInterruption(Now()-verifiedAt,kPortProtocolBuild)) {
			// iOS allows a brief network interruption after a freshly validated
			// enabled directory. Do not extend its original verification time.
			++generation;NoteJournal(session,JournalEvent::CatalogFailed);doneCheck(true,{},true);return;
		}
		abort(Failure());
	}
	void doneCheck(bool value,QString why={},bool retainTime=false) {
		NoteJournal(session,value?JournalEvent::CatalogReady:JournalEvent::CatalogDenied);
		deadline.stop();clearDownload();allowed=value;
		if(!retainTime)verifiedAt=Now();
		auto library=Library(session);library.insert(u"catalogAllowedV1"_q,value);library.insert(u"catalogVerifiedV1"_q,qint64(verifiedAt));Save(session,std::move(library));
		auto fn=std::move(checked);checked={};if(fn)fn(value,std::move(why));
	}
	void doneNext(QList<QPair<int,QString>> rows,bool more,QString error={}){if(error.isEmpty())NoteJournal(session,JournalEvent::CatalogPage,int(rows.size()));deadline.stop();clearDownload();auto fn=std::move(loaded);loaded={};if(fn)fn(std::move(rows),more,std::move(error));}
	void reset(){++generation;deadline.stop();clearDownload();checked={};loaded={};allowed=false;peer=nullptr;control.reset();directory.reset();parts.clear();partIndex=0;ranker.reset();reserved.clear();previous.clear();legacy=false;verifiedAt=0.;manifestDigest.clear();scope.reset();served.clear();servedWeights.clear();reasons.clear();history=LoadHistory(session);}
	void startCheck(std::function<void(bool,QString)> fn){
		if(active()){fn(freshGate(),freshGate()?QString():Failure());return;}
		if(!consent()){fn(false,Failure());return;}
		checked=std::move(fn);const auto token=++generation;deadline.start(22000);
		ResolvePinned(session,api,u"pawlygramindexes"_q,PeerId(ChannelId(kIndexChannel)),[this,token](PeerData *p){if(token!=generation)return;peer=p?p->asChannel():nullptr;if(!peer){abort(Failure());return;}recent(token,false);});
	}
	void recent(int token,bool targeted){
		if(token!=generation||!peer)return;
		auto done=[this,token,targeted](const MTPmessages_Messages &messages){if(token!=generation)return;const auto accepted=Accept(session,messages,peer);if(!accepted){abort(Failure());return;}scan(token,*accepted,targeted);};
		auto fail=[this,token]{if(token==generation)transientFailure();};
		if(!targeted){api.request(MTPmessages_GetHistory(peer->input(),MTP_int(0),MTP_int(0),MTP_int(0),MTP_int(12),MTP_int(0),MTP_int(0),MTP_long(0))).done(std::move(done)).fail(std::move(fail)).send();return;}
		api.request(MTPmessages_Search(MTP_flags(0),peer->input(),MTP_string(u"PawlyGramManifest"_q),MTP_inputPeerEmpty(),MTPInputPeer(),MTPVector<MTPReaction>(),MTP_int(0),MTP_inputMessagesFilterEmpty(),MTP_int(0),MTP_int(0),MTP_int(0),MTP_int(0),MTP_int(12),MTP_int(0),MTP_int(0),MTP_long(0))).done(std::move(done)).fail(std::move(fail)).send();
	}
	void fetch(HistoryItem *item,qint64 size,std::function<void(QByteArray)> fn){
		clearDownload();doc=File(item);expected=size;downloaded=std::move(fn);
		if(!doc||size<1||size>Storage::kMaxFileInMemory||doc->size!=size){abort(Failure());return;}
		view=doc->createMediaView();poll.start();
		if(view->loaded(true)){readBytes();return;}
		if(!doc->loading()){doc->forceToCache(true);doc->save(Data::FileOrigin(item->fullId()),QString(),LoadFromCloudOrLocal,true);}
		readBytes();
	}
	void readBytes(){
		if(!doc||!view||!downloaded)return;
		auto bytes=view->bytes();
		if(bytes.isEmpty()&&view->loaded(true)){
			const auto &loc=doc->location(true);if(loc.accessEnable()){QFile file(loc.name());if(file.open(QIODevice::ReadOnly)&&file.size()==expected)bytes=file.read(expected+1);loc.accessDisable();}
		}
		if(bytes.isEmpty())return;
		if(bytes.size()!=expected){abort(Failure());return;}
		auto fn=std::move(downloaded);clearDownload();fn(std::move(bytes));
	}
	quint64 knownRevision() const {return std::max<quint64>(control?control->revision:0,Id(Library(session).value(QString(kControlRevision))));}
	void install(Control header,std::optional<Directory> parsed,QByteArray digest={}){
		if(header.revision<knownRevision()||(header.enabled&&!header.requiresUpdate(kPortProtocolBuild)&&!parsed)){abort(Failure());return;}
		const auto same=control&&control->revision==header.revision&&directory&&parsed&&manifestDigest==digest;
		manifestDigest=std::move(digest);
		control=header;directory=std::move(parsed);legacy=false;
		if (directory) {
			InstallTopicRules(directory->subjects,directory->revision);
			std::set<TopicId> known;
			const auto names=CurrentTopicRules().names();for(const auto &[id,name]:names)known.insert(id);
			auto updated=LoadHistory(session);updated.mergeTopics(known);SaveHistory(session,updated);history=std::move(updated);
		}
		{ auto lib=Library(session); QJsonArray sponsors; QSet<quint64> ids; if(directory) for(auto id:directory->sponsors){sponsors.append(QString::number(id));ids.insert(quint64(id));}
		  const auto checked=QDateTime::currentSecsSinceEpoch();lib.insert(u"sponsorsV1"_q,sponsors);lib.insert(u"sponsorsCheckedV1"_q,checked);session.settings().setClipSponsors(std::move(ids),checked);Save(session,std::move(lib)); }
		auto lib=Library(session);lib.insert(QString(kControlRevision),QString::number(header.revision));Save(session,std::move(lib));
		if(!header.enabled||header.requiresUpdate(kPortProtocolBuild)){ranker.reset();parts.clear();partIndex=0;reserved.clear();doneCheck(false,header.requiresUpdate(kPortProtocolBuild)?Local("Update PawlyGram to use Clips.","Обновите PawlyGram для просмотра клипов."):header.reason);return;}
		if(!same){ranker.reset();parts.clear();partIndex=0;reserved.clear();previous.clear();history=LoadHistory(session);for(const auto &part:directory->parts)if(part.day>=header.minimumDay(Now()))parts.push_back(part);
			if(parts.size()>2){TopicWeights profile=history.adjustments;for(const auto &[tag,w]:history.imported)profile[tag]+=w;for(const auto &[id,e]:history.events)if(e.features&&e.points()!=0)for(const auto &[tag,w]:*e.features)profile[tag]+=w*e.points();const auto score=[&](const IndexPart &p){double sum=0;for(size_t i=0;i<std::min<size_t>(8,p.topics.size());++i)sum+=profile[p.topics[i]];return double(p.day)+10*std::tanh(sum/16);};std::stable_sort(parts.begin()+1,parts.end(),[&](const auto &a,const auto &b){return score(a)>score(b);});}
		}
		doneCheck(true);
	}
	void scan(int token,const QList<HistoryItem*> &items,bool targeted){
		for(auto item:items){const auto file=File(item);const auto name=file?file->filename():QString();const auto text=item->originalText().text;
			const auto modern=name.startsWith(u"PawlyGramManifest-"_q)&&name.endsWith(u".json"_q);
			if(!modern&&!text.startsWith(u"PawlyGramManifest"_q))continue;
			const auto old=modern?std::optional<Control>{}:ReadControl(text);
			if(!file||file->size<1||file->size>kManifestMax||(!modern&&(!old||old->schema!=3||name!=u"pg-manifest-"_q+QString::number(old->revision)+u".json"_q))){abort(Failure());return;}
			if(old&&(!old->enabled||old->requiresUpdate(kPortProtocolBuild))){install(*old,std::nullopt);return;}
			const auto mid=int(item->id.bare);fetch(item,file->size,[this,token,old,name,mid](QByteArray bytes){if(token!=generation)return;const auto header=old?old:ReadControlDocument(bytes,name);if(!header){abort(Failure());return;}const auto parsed=header->enabled&&!header->requiresUpdate(kPortProtocolBuild)?ReadDirectory(bytes,*header,mid):std::optional<Directory>{};install(*header,parsed,QCryptographicHash::hash(bytes,QCryptographicHash::Sha256));});return;
		}
		// Legacy index is allowed only on a fresh account with no previously verified control revision.
		if(!targeted&&!knownRevision()&&!items.empty()&&items.front()->originalText().text.startsWith(u"PawlyGram · PGC2"_q)){
			for(auto item:items){const auto file=File(item);if(!file)continue;const auto name=file->filename();if(!name.startsWith(u"pawlygram-"_q)||!name.endsWith(u".bin"_q)||file->size<64||file->size>kMaxSnapshotBytes)continue;bool ok=false;const auto revision=name.mid(10,name.size()-14).toULongLong(&ok);if(!ok||!revision)continue;fetch(item,file->size,[this,token,revision](QByteArray bytes){if(token!=generation)return;const auto snap=ReadSnapshot(bytes,kSourceChannel,0);if(!snap||snap->revision!=revision){abort(Failure());return;}legacy=true;ranker=MakeRanker(*snap);ActiveRankers[&session]=ranker;doneCheck(true);});return;}
		}
		if(!targeted){recent(token,true);return;}abort(Failure());
	}
	void next(std::function<void(QList<QPair<int,QString>>,bool,QString)> fn){
		if(active()||!freshGate()){fn({},false,Failure());return;}
		loaded=std::move(fn);++generation;deadline.start(24000);select();
	}
	void select() {
		if (!freshGate()) { abort(Failure()); return; }
		if (!ranker) { loadPart(); return; }
		history = LoadHistory(session);
		const auto prefs = session.settings().clipsPreferences();
		auto model = prefs.recommendations ? history : RankHistory();
		const auto lang = Lang::GetInstance().id().toLower();
		const auto language = lang.startsWith(u"ru") ? std::uint8_t(1) : (lang.startsWith(u"uk") ? std::uint8_t(3) : std::uint8_t(2));
		const auto day = control ? control->minimumDay(Now()) : 0;
		const auto token = generation;
		const auto weak = QPointer<Impl>(this);
		const auto now = Now();
		const auto seed = rng();
		// Catalog ranking can scan thousands of rows. Only the immutable model
		// and a snapshot of local signals enter the worker; no Telegram objects.
		crl::async([weak, token, ranker = ranker, scope = scope, history = history,
				model = std::move(model), reserved = reserved, previous = previous,
				language, now, day, seed]() mutable {
			std::vector<RankPick> picks;
			if (scope) {
				for (const auto id : ranker->matching(*scope, history, reserved, day))
					picks.push_back({id, 0, std::nullopt, 0., 0., 0., false});
			} else {
				std::mt19937_64 random(seed);
				picks = ranker->page(model, reserved, previous, language, now, random, false, day);
			}
			crl::on_main([weak, token, picks = std::move(picks)]() mutable {
				if (weak && token == weak->generation) weak->finishPicks(std::move(picks));
			});
		});
	}
	void finishPicks(std::vector<RankPick> picks) {
		if (!freshGate() || !ranker) { abort(Failure()); return; }
		QList<QPair<int,QString>> result;
		for (const auto &pick : picks) {
			reserved.insert(pick.id);
			previous.push_back(pick.id);
			if (previous.size() > 12) previous.erase(previous.begin());
			const auto row = ranker->row(pick.id);
			if (!row || (directory && directory->withdrawn.count(row->mid))) continue;
			result.push_back({row->mid, QString::number(pick.id)});
			served[pick.id] = *row;
			if (auto weights = ranker->weights(pick.id)) servedWeights[pick.id] = *weights;
			if (!scope) reasons[pick.id] = pick;
		}
		if (!result.empty()) { doneNext(std::move(result), true); return; }
		ranker.reset();
		loadPart();
	}
	void loadPart() {
		if (legacy || !directory || partIndex >= parts.size()) { doneNext({}, false); return; }
		currentPart = parts[partIndex];
		const auto token = generation;
		const auto part = currentPart;
		api.request(MTPchannels_GetMessages(peer->inputChannel(), MTP_vector<MTPInputMessage>(1,MTP_inputMessageID(MTP_int(part.mid))))).done([this,token,part](const MTPmessages_Messages &messages) {
			if (token != generation) return;
			const auto items = Accept(session,messages,peer);
			if (!items) { abort(Failure()); return; }
			HistoryItem *item = nullptr;
			for (auto candidate : *items) if (candidate->id == part.mid) { if (item) { abort(Failure()); return; } item = candidate; }
			const auto file = File(item);
			if (!item || !file || file->filename() != u"pg-part-"_q+QString::number(part.bucket)+QChar('-')+QString::number(part.revision)+u".bin"_q || file->size != part.size) { abort(Failure()); return; }
			fetch(item,part.size,[this,token,part](QByteArray bytes) {
				if (token != generation) return;
				auto weak = QPointer<Impl>(this);
				crl::async([weak, token, part, bytes = std::move(bytes)] {
					const auto snap = ReadPart(bytes,part);
					auto ranked = snap ? MakeRanker(*snap) : nullptr;
					crl::on_main([weak, token, ranked = std::move(ranked)]() mutable {
						if (!weak || token != weak->generation) return;
						if (!ranked || !weak->freshGate()) { weak->abort(Failure()); return; }
						++weak->partIndex;
						weak->ranker = std::move(ranked);
						ActiveRankers[&weak->session] = weak->ranker;
						weak->select();
					});
				});
			});
		}).fail([this,token] { if (token == generation) abort(Failure()); }).send();
	}

	void record(ClipId id,const std::function<void(HistoryEvent&)> &fn){if(!id||!freshGate())return;history=LoadHistory(session);history.record(id,Now(),[&](auto &e){fn(e);if(const auto row=served.find(id);row!=served.end()){e.author=row->second.author;e.sound=row->second.sound;}if(const auto weights=servedWeights.find(id);weights!=servedWeights.end())e.features=weights->second;});SaveHistory(session,history);}
};

CatalogSession::CatalogSession(not_null<Main::Session*> session):_impl(std::make_unique<Impl>(session)){}
CatalogSession::~CatalogSession()=default;
void CatalogSession::check(std::function<void(bool,QString)> fn){_impl->startCheck(std::move(fn));}
void CatalogSession::next(std::function<void(QList<QPair<int,QString>>,bool,QString)> fn){_impl->next(std::move(fn));}
void CatalogSession::reset(){_impl->reset();}
void CatalogSession::noteDisplay(ClipId id){if(!_impl->freshGate()||!id)return;_impl->history=LoadHistory(_impl->session);_impl->history.noteDisplay(id);SaveHistory(_impl->session,_impl->history);}
void CatalogSession::recordLike(ClipId id,bool value){_impl->record(id,[=](auto &e){e.liked=value;});}
void CatalogSession::recordViewing(ClipId id,const Viewing &v){_impl->record(id,[&](auto &e){e.saveSample(v);if(!e.seen||v.points()>e.watched)e.watched=v.points();e.seen=true;});}
void CatalogSession::recordShared(ClipId id){_impl->record(id,[](auto &e){e.shared=true;});}
void CatalogSession::recordCommented(ClipId id){_impl->record(id,[](auto &e){e.commented=true;});}

RankHistory LoadLocalHistory(Main::Session &session){return LoadHistory(session);}
void SaveLocalHistory(Main::Session &session,const RankHistory &history){SaveHistory(session,history);}
TopicWeights CatalogSession::exportInterests() const {
	const auto current=LoadHistory(_impl->session);auto result=current.imported;
	const auto active=_impl->ranker?_impl->ranker:ActiveRankers[&_impl->session].lock();
	if(active){const auto profile=active->learn(current,Now());for(const auto &[id,value]:profile.longTerm)result[id]=std::clamp(value,-12.,12.);}
	else {
		// Loaded events keep verified feature weights even if the source part
		// has aged out. Reconstruct the local signal without a network request.
		RankHistory evidence=current; evidence.imported.clear();evidence.adjustments.clear();
		const auto learned=Ranker({},{}).learn(evidence,Now());
		const auto decay=std::pow(2.,-std::max(0.,Now()-current.importedAt)/(42*86400.));
		for(auto &[id,value]:result)value*=decay;
		for(const auto &[id,value]:learned.longTerm)result[id]=std::clamp(result[id]+value,-12.,12.);
		for(const auto &[id,value]:current.adjustments)result[id]=std::clamp(result[id]+value,-12.,12.);
	}
	const auto names=CurrentTopicRules().names();for(auto it=result.begin();it!=result.end();)if(!names.count(it->first))it=result.erase(it);else++it;
	return result;
}
void CatalogSession::importInterests(TopicWeights values,bool replace){
	auto history=LoadHistory(_impl->session);if(replace){history.adjustments.clear();for(auto it=history.events.begin();it!=history.events.end();)if(it->second.mark>=0)it=history.events.erase(it);else++it;}
	const auto names=CurrentTopicRules().names();for(auto it=values.begin();it!=values.end();)if(!names.count(it->first)||!std::isfinite(it->second)||std::abs(it->second)>12.)it=values.erase(it);else++it;
	history.imported=std::move(values);history.importedAt=Now();SaveHistory(_impl->session,history);_impl->history=std::move(history);
}
void CatalogSession::adjustTopic(TopicId topic,double delta){
	if(!topic||!std::isfinite(delta)||!CurrentTopicRules().names().count(topic))return;
	auto history=LoadHistory(_impl->session);const auto value=std::clamp(delta,-12.,12.);if(value==0.)history.adjustments.erase(topic);else history.adjustments[topic]=value;
	SaveHistory(_impl->session,history);_impl->history=std::move(history);
}

bool CatalogAllowPublicPreview(Main::Session &session){
	return session.settings().clipPublicPreviewAllowed();
}

bool IsCatalogSponsor(Main::Session &session,ClipId user){
	return user&&session.settings().isClipSponsor(user);
}
bool CatalogSession::mark(ClipId id,int value){
	if(!_impl->freshGate()||!_impl->served.count(id)||value<-1||value>1)return false;
	_impl->record(id,[=](auto &e){e.mark=value;});return true;
}
bool CatalogSession::hideAuthor(ClipId id,QString name){
	const auto i=_impl->served.find(id);if(!_impl->freshGate()||i==_impl->served.end()||!i->second.author)return false;
	auto history=LoadHistory(_impl->session);history.hiddenAuthors.insert(i->second.author);if(!name.isEmpty())history.authorNames[i->second.author]=name.left(256).toStdString();SaveHistory(_impl->session,history);_impl->history=std::move(history);return true;
}
QList<QPair<int,QString>> CatalogSession::topics(ClipId id) const {
	QList<QPair<int,QString>> result;const auto i=_impl->served.find(id);if(i==_impl->served.end())return result;const auto names=CurrentTopicRules().names();for(const auto tag:i->second.tags)if(auto name=names.find(tag);name!=names.end())result.push_back({int(tag),name->second});return result;
}
QString CatalogSession::reason(ClipId id) const {
	const auto found=_impl->reasons.find(id);if(found==_impl->reasons.end())return Local("This clip came directly from the channel.","Клип из канала без персонального подбора.");
	const auto &pick=found->second;QStringList lines;const auto names=CurrentTopicRules().names();
	switch(pick.reason){
	case 1:lines.push_back(Local("This matches your recent interests.","Вы недавно смотрели похожие клипы."));break;
	case 2:lines.push_back(Local("This is related to topics you like.","Эта тема близка к тем, которые вам нравятся."));break;
	case 3:lines.push_back(Local("A recent clip from the last 30 days.","Свежий клип за последние 30 дней."));break;
	case 4:lines.push_back(Local("An occasional new topic adds variety to your feed.","Иногда мы предлагаем что-то новое, чтобы лента была разнообразнее."));break;
	default:
		if(pick.topic&&pick.weight>.01&&names.count(*pick.topic))lines.push_back(Local("This matches your interest in %1.","Вам интересна тема «%1».").arg(names.at(*pick.topic)));
		else lines.push_back(Local("We consider how new and popular clips are.","Мы учитываем свежесть и популярность клипов."));break;
	}
	if(pick.authorWeight>0)lines.push_back(Local("You've enjoyed this creator before.","Вам уже нравились клипы этого автора."));
	if(pick.soundWeight>=4)lines.push_back(Local("You've enjoyed clips with this sound.","Вы положительно реагировали на клипы с этим звуком."));
	QStringList topicsNames;for(const auto &[tag,name]:topics(id)){if(topicsNames.size()==3)break;topicsNames.push_back(name);}if(!topicsNames.empty())lines.push_back(Local("Topics · ","Темы — ")+topicsNames.join(u", "_q));
	lines.push_back(Local("Choose Interested or Not interested in the clip menu to tune your feed.","Чтобы изменить подборку, нажмите «Интересно» или «Неинтересно» в меню клипа."));return lines.join(u"\n\n"_q);
}
void CatalogSession::setScope(std::optional<RankScope> scope){_impl->scope=std::move(scope);}
bool CatalogSession::eligible(int mid,ClipId id,bool filterMix) const {
	if(!_impl->freshGate()||mid<=0||!id||(_impl->directory&&_impl->directory->withdrawn.count(mid)))return false;
	if(!filterMix)return true;
	const auto &history=_impl->history;const auto e=history.events.find(id);
	if(e!=history.events.end()&&(e->second.liked||e->second.excludedAsSeen()||e->second.mark<0||(e->second.author&&history.hiddenAuthors.count(*e->second.author))||(e->second.features&&std::any_of(e->second.features->begin(),e->second.features->end(),[&](const auto &w){return history.hiddenTags.count(w.first);}))))return false;
	return !_impl->ranker||!_impl->ranker->hidden(id,history);
}
} // namespace Pawlygram::Clips
