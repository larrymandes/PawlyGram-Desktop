// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_chat_covers.h"
#include "pawlygram/clips_cover_policy.h"
#include "pawlygram/clips_catalog.h"
#include "pawlygram/clips_domain.h"
#include "pawlygram/clips_media_request.h"
#include "pawlygram/clips_navigation.h"
#include "core/application.h"
#include "core/click_handler_types.h"
#include "data/data_file_origin.h"
#include "data/data_media_types.h"
#include "data/data_photo_media.h"
#include "data/data_session.h"
#include "data/data_web_page.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/view/history_view_cursor_state.h"
#include "history/view/history_view_element.h"
#include "history/view/media/history_view_media.h"
#include "lang/lang_instance.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "mtproto/sender.h"
#include "ui/image/image.h"
#include "ui/chat/chat_style.h"
#include "window/window_session_controller.h"

#include <QtCore/QBuffer>
#include <QtCore/QCache>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtGui/QImageReader>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtNetwork/QNetworkAccessManager>
#include <QtWidgets/QApplication>
#include <map>

namespace Pawlygram::Clips {
namespace {
// This adapter never submits a conversation identifier, original text, OAuth
// state, headers from Telegram or a remote thumbnail URL supplied by a chat.
QUrl Candidate(HistoryItem *item) {
	if (!item) return {};
	const auto &t = item->originalText();
	if (!t.text.contains(u"tiktok.com",Qt::CaseInsensitive)) return {};
	const auto spoiler=std::any_of(t.entities.begin(),t.entities.end(),[](const auto &e){return e.type()==EntityType::Spoiler;});
	const auto media=item->media();const auto page=media?media->webpage():nullptr;
	if(!CoverPolicy::Candidate(CanOpenShared(item),item->isSponsored(),spoiler,
			media && (!page||media->hasSpoilerForPreview()),page && (page->photo||page->document)))return {};
	return FirstPost(t.text);
}
class Queue;
std::map<QWidget*,Queue*> &Owners() {static std::map<QWidget*,Queue*> result;return result;}
class Queue final : public QObject {
	struct Work final : QObject {
		explicit Work(Queue *q,Main::Session &s) : QObject(q), api(&s.mtp()) {}
		MTP::Sender api;
		std::shared_ptr<Data::PhotoMedia> photo;
		QTimer timer;
		qint64 began=0;
		bool direct=false;
	};
	struct Row { QString key; FullMsgId id; bool visible=false; };
public:
	Queue(QWidget *owner,not_null<History*> h) : QObject(owner),host(owner),history(h), images(4*1024), compressed(4*1024) {
		owner->installEventFilter(this);
		check.setInterval(250);
		connect(&check,&QTimer::timeout,this,[this]{ if(!active() || (!live.empty() && !CatalogAllowPublicPreview(history->session()))) clear(); });
		history->session().settings().clipsPreferencesValue() | rpl::on_next([this](const Preferences &prefs) {
			if (!prefs.chatCovers && !live.empty()) clear();
		},life);
		history->session().lifetime().add([weak=QPointer<Queue>(this)]{ if(weak) delete weak.data(); });
	}
	~Queue() { if (Owners().contains(host) && Owners()[host]==this) Owners().erase(host); }
	QWidget *const host;
	const not_null<History*> history;
	void range(int a,int b){
		if(a!=first || b!=last){warmed.clear();lastTop={};}
		first=a; last=b;
	}
	void clear(){
		pending.clear(); watched.clear(); cool.clear(); warmed.clear(); lastTop={}; images.clear(); compressed.clear(); check.stop();
		const auto previous=std::exchange(live,{});
		for (auto task:previous) delete task;
	}
	bool active() const {
		return host->isVisible() && host->window()->isActiveWindow() && !QApplication::activeModalWidget()
			&& qApp->applicationState()==Qt::ApplicationActive && !Core::App().passcodeLocked();
	}
	QImage image(not_null<HistoryItem*> item,const QUrl &url,bool visible) {
		if (!active()) return {};
		const auto key=url.toString();
		if (const auto i=images.object(key)) return *i;
		if (const auto bytes=compressed.object(key)) {
			const auto i=decode(*bytes);
			if (!i.isNull()) { images.insert(key,new QImage(i),int(i.sizeInBytes()/1024)+1); return i; }
		}
		if (key.isEmpty()) return {};
		watched[key].insert(item->fullId());
		if (live.contains(key) || cool.value(key)>QDateTime::currentMSecsSinceEpoch()) return {};
		const auto it=std::find_if(pending.begin(),pending.end(),[&](const Row &r){return r.key==key;});
		if (it!=pending.end()) { if(visible) it->visible=true; }
		else pending.push_back({key,item->fullId(),visible});
		schedule();
		return {};
	}
	void warm(not_null<HistoryView::Element*> top) {
		if (top->data()->fullId()==lastTop || !active()) return;
		lastTop=top->data()->fullId(); warmed.clear();
		auto p=top.get();
		CoverPolicy::LookBehind([&]{p=p->previousInBlocks();return p&&p->history()==history;},[&]{
			const auto url=Candidate(p->data());
			if(url.isEmpty())return false;
			warmed.insert(p->data()->fullId());image(p->data(),url,false);return true;
		});
	}
	bool eventFilter(QObject *obj,QEvent *event) override {
		if (obj==host && event->type()==QEvent::Hide) clear();
		return QObject::eventFilter(obj,event);
	}
private:
	static QImage decode(const QByteArray &bytes) {
		if (bytes.isEmpty() || bytes.size()>2*1024*1024) return {};
		QBuffer buffer; buffer.setData(bytes); buffer.open(QIODevice::ReadOnly);
		QImageReader reader(&buffer);
		auto size=reader.size();
		if (!size.isValid() || qint64(size.width())*size.height()>16777216) return {};
		size.scale(384,384,Qt::KeepAspectRatio);
		reader.setScaledSize(size); reader.setAutoTransform(true);
		return reader.read();
	}
	bool allowed(const Row &r,bool direct=false) const {
		if (!active() || !CatalogAllowPublicPreview(history->session())) return false;
		if (direct && !history->session().settings().clipsPreferences().chatCovers) return false;
		auto item=history->owner().message(r.id);
		if(!item || item->history()!=history || Candidate(item).toString()!=r.key) return false;
		const auto view=item->mainView();
		const auto onscreen=view && view->context()==HistoryView::Context::History
			&& view->delegate()->elementIntersectsRange(view,first,last);
		return CoverPolicy::Network(active(),CatalogAllowPublicPreview(history->session()),true,onscreen,
			warmed.contains(r.id),direct,history->session().settings().clipsPreferences().chatCovers);
	}
	void schedule(){ if(!scheduled){scheduled=true;QTimer::singleShot(0,this,[this]{scheduled=false;pump();});} }
	void pump(){
		while (live.size()<CoverPolicy::Concurrent && !pending.empty()) {
			auto it=CoverPolicy::Next(pending);
			const auto row=*it;pending.erase(it);
			if (!allowed(row)) { watched.remove(row.key); continue; }
			auto w=new Work(this,history->session()); live.insert(row.key,w); w->began=QDateTime::currentMSecsSinceEpoch();
			check.start();
			w->timer.setInterval(180);
			connect(&w->timer,&QTimer::timeout,w,[this,w,row]{
				if(!allowed(row)) { finish(row,{});return; }
				if(w->photo) if(auto image=w->photo->image(Data::PhotoSize::Thumbnail)) {
					auto result=image->original();
					if(!result.isNull()){finish(row,result);return;}
				}
				const auto age=QDateTime::currentMSecsSinceEpoch()-w->began;
				if(age>=CoverPolicy::FallbackMs && !w->direct && history->session().settings().clipsPreferences().chatCovers) direct(row,w);
				else if(age>18000) finish(row,{});
			});
			w->timer.start();
			w->api.request(MTPmessages_GetWebPagePreview(MTP_flags(0),MTP_string(row.key),MTPVector<MTPMessageEntity>())).done(
				[this,row,weak=QPointer<Work>(w)](const MTPmessages_WebPagePreview &value){
				if(!weak||live.value(row.key)!=weak.data()||!allowed(row))return;
				const auto &m=value.data().vmedia();
				if(m.type()!=mtpc_messageMediaWebPage)return;
				const auto &page=m.c_messageMediaWebPage().vwebpage();
				if(page.type()!=mtpc_webPage)return;
				if(CanonicalPost(qs(page.c_webPage().vurl())).toString()!=row.key)return;
				const auto resolved=history->owner().processWebpage(page);
				if(!weak||!resolved->photo)return;
				weak->photo=resolved->photo->createMediaView();
				weak->photo->wanted(Data::PhotoSize::Thumbnail,Data::FileOrigin(row.id));
			}).send();
		}
		if(live.empty())check.stop();
	}
	void direct(Row row,Work *w){
		if(!allowed(row,true)) { finish(row,{});return; }
		w->direct=true;
		ResolvePost(QUrl(row.key),w,[this,row,weak=QPointer<Work>(w)](Page result){
			if(!weak || live.value(row.key)!=weak.data())return;
			if(!allowed(row,true)){finish(row,{});return;}
			if(result.clips.isEmpty()||!IsMediaUrl(result.clips.front().cover)){finish(row,{});return;}
			FetchMedia(&net,weak,result.clips.front().cover,std::nullopt,2*1024*1024,{},[this,row,weak](MediaBytes bytes){
				if(!weak||live.value(row.key)!=weak.data())return;
				finish(row,allowed(row,true)?decode(bytes.data):QImage());
			});
		});
	}
	void finish(Row row,QImage img){
		auto *w=live.take(row.key); if(!w)return;
		w->timer.stop();w->deleteLater();
		if(!img.isNull()){
			img=img.scaled(384,384,Qt::KeepAspectRatio,Qt::SmoothTransformation);
			QByteArray bytes;QBuffer buf(&bytes);buf.open(QIODevice::WriteOnly);
			if(img.save(&buf,"JPEG",78)&&bytes.size()<192*1024)compressed.insert(row.key,new QByteArray(bytes),int(bytes.size()/1024)+1);
			images.insert(row.key,new QImage(img),int(img.sizeInBytes()/1024)+1);
		}else cool.insert(row.key,QDateTime::currentMSecsSinceEpoch()+60000);
		for(const auto id:watched.take(row.key))if(auto item=history->owner().message(id))history->owner().requestItemRepaint(item);
		schedule();
	}
	QNetworkAccessManager net;
	QTimer check;
	QCache<QString,QImage> images;
	QCache<QString,QByteArray> compressed;
	QMap<QString,Work*> live;
	QList<Row> pending;
	QMap<QString,std::set<FullMsgId>> watched;
	std::set<FullMsgId> warmed;
	FullMsgId lastTop;
	QMap<QString,qint64> cool;
	bool scheduled=false;
	int first=0,last=0;
	rpl::lifetime life;
};
Queue *For(History *history){
	for(const auto &[widget,q]:Owners())if(q->history==history && widget->isVisible())return q;
	return nullptr;
}

class Card final : public HistoryView::Media {
public:
	Card(not_null<HistoryView::Element*> e,QUrl url) : Media(e),_url(std::move(url)) {
		const auto id=e->data()->fullId();
		_link=std::make_shared<LambdaClickHandler>([url=_url,id](ClickContext ctx){
			const auto view=ctx.other.value<ClickHandlerContext>();
			if(const auto w=view.sessionWindow.get()) OpenSharedFromChat(w,id,url);
		});
	}
	QSize countOptimalSize() override {return {style::ConvertScale(250),style::ConvertScale(86)};}
	QSize countCurrentSize(int w) override {return {std::min(w,maxWidth()),style::ConvertScale(86)};}
	bool toggleSelectionByHandlerClick(const ClickHandlerPtr &p) const override {return p==_link;}
	bool dragItemByHandler(const ClickHandlerPtr &p) const override {return p==_link;}
	bool needsBubble() const override {return true;}
	bool customInfoLayout() const override {return false;}
	bool isDisplayed() const override {return CatalogAllowPublicPreview(_parent->history()->session()) && Candidate(_parent->data())==_url;}
	bool hideMessageText() const override {return false;}
	bool aboveTextByDefault() const override {return false;}
	void draw(QPainter &p,const HistoryView::PaintContext &context) const override {
		const auto item=_parent->data();
		auto q=For(_parent->history());
		const auto valid=Candidate(item)==_url && CatalogAllowPublicPreview(item->history()->session());
		if(!valid)return;
		const auto image=q?q->image(item,_url,true):QImage();
		const auto r=QRect(0,0,width(),height()).adjusted(3,3,-3,-5);
		if(r.isEmpty())return;
		const auto color=context.messageStyle();
		p.save();p.setRenderHint(QPainter::Antialiasing);p.setPen(Qt::NoPen);
		auto panel=color->msgServiceFg->c; panel.setAlpha(23);p.setBrush(panel);p.drawRoundedRect(r,8,8);
		auto thumb=QRect(r.topLeft(),QSize(r.height(),r.height()));
		if(!image.isNull()){
			auto crop=image.rect();if(crop.width()>crop.height())crop.setLeft((crop.width()-crop.height())/2),crop.setWidth(crop.height());else crop.setTop((crop.height()-crop.width())/2),crop.setHeight(crop.width());
			QPainterPath path;path.addRoundedRect(thumb,7,7);p.save();p.setClipPath(path);p.drawImage(thumb,image,crop);p.restore();
		}else{auto placeholder=color->msgServiceFg->c;placeholder.setAlpha(48);p.setBrush(placeholder);p.drawRoundedRect(thumb,7,7);}
		p.setPen(color->historyTextFg);p.drawText(r.adjusted(thumb.width()+8,0,-5,0),Qt::AlignVCenter|Qt::AlignLeft,Lang::GetInstance().id().startsWith(u"ru")?u"▶  Клипы"_q:u"▶  Clips"_q);p.restore();
	}
	HistoryView::TextState textState(QPoint point,HistoryView::StateRequest) const override {
		auto result=HistoryView::TextState(_parent);
		if(QRect(0,0,width(),height()).contains(point))result.link=_link;
		return result;
	}
private:QUrl _url;ClickHandlerPtr _link;
};
}
void AttachChatCovers(QWidget *host,not_null<History*> history,int top,int bottom){
	if(!host)return;
	const auto it=Owners().find(host);
	if(it!=Owners().end()){if(it->second->history==history){it->second->range(top,bottom);return;}delete it->second;}
	auto q=new Queue(host,history);q->range(top,bottom);Owners()[host]=q;
}
void WarmChatCovers(QWidget *host,not_null<HistoryView::Element*> top){
	if(const auto it=Owners().find(host);it!=Owners().end())it->second->warm(top);
}
void CancelChatCovers(Main::Session &s){
	for(const auto &[widget,q]:Owners())if(&q->history->session()==&s)q->clear();
}
std::unique_ptr<HistoryView::Media> MakeChatCover(not_null<HistoryView::Element*> view){
	if(view->context()!=HistoryView::Context::History)return {};
	const auto url=Candidate(view->data());
	if(url.isEmpty()||!CatalogAllowPublicPreview(view->history()->session()))return {};
	return std::make_unique<Card>(view,url);
}
} // namespace Pawlygram::Clips
