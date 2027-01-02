// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_cache_account.h"

#include "pawlygram/clips_chat_covers.h"
#include "pawlygram/clips_domain.h"
#include "pawlygram/clips_session.h"
#include "pawlygram/clips_session_policy.h"
#include "core/application.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "window/window_session_controller.h"

#include <QtCore/QDateTime>
#include <QtCore/QJsonDocument>
#include <QtCore/QSet>
#include <QtCore/QTimer>
#include <map>

namespace Pawlygram::Clips {
namespace {
qint64 ReceiptUntil(Main::Session &session) {
	const auto data=QJsonDocument::fromJson(session.settings().clipsLibrary()).object();
	const auto checked=data.value(u"v1Checked"_q).toInteger();
	return data.value(u"v1Receipt"_q).toInt()>0 && Policy::Fresh(checked,QDateTime::currentSecsSinceEpoch()) ? checked+Policy::AccessSeconds : 0;
}
struct AccountCache;
std::map<Main::Session*,std::unique_ptr<AccountCache>> &Registry();
class Startup final : public QObject {
public:
	Startup(QObject *parent,not_null<Window::SessionController*> c,MediaCache *cache)
	:QObject(parent),_controller(base::make_weak(c)),_session(base::make_weak(&c->session())),_cache(cache),_feed(c){}
	void start() {
		if(!allowed()){stop();return;}
		QTimer::singleShot(30000,this,[this]{stop();});
		_feed.open(FeedTab::ForYou,[this](const FeedSnapshot &s){
			if(_stopped)return;
			if(!allowed()){stop();return;}
			if(!s.permitted){if(!s.loading)stop();return;}
			const auto until=std::min(s.accessUntil,ReceiptUntil(*_session.get()));
			if(until<=QDateTime::currentSecsSinceEpoch()){stop();return;}
			_cache->setAccess(until);
			if(!_cache->warmingAllowed()){stop();return;}
			if(_started || s.entries.isEmpty()){if(!s.loading && !s.hasMore && s.entries.isEmpty())stop();return;}
			_started=true;
			QSet<QUrl> distinct;
			for(const auto &row:s.entries){
				if(distinct.size()>=2)break;
				const auto link=CanonicalPost(row.post.toString());
				if(!link.isEmpty())distinct.insert(link);
			}
			_pending=distinct.size();
			if(!_pending){stop();return;}
			for(const auto &link:distinct)ResolvePost(link,this,[this](Page page){
				if(_stopped)return;
				if(!allowed()||!_cache->warmingAllowed()){stop();return;}
				if(!page.clips.isEmpty()){
					const auto &clip=page.clips.front();
					if(!clip.photos.isEmpty())_cache->warmGallery(clip.photos.front(),int(clip.photos.size()));
					else _cache->warm(clip.quality(_session->settings().clipsPreferences().preferHD));
				}
				if(--_pending==0)stop();
			});
		});
	}
	void stop(){_stopped=true;deleteLater();}
private:
	bool allowed() const {
		if(!_controller||!_session||!_cache||&_controller->session()!=_session.get()
			||Core::App().passcodeLocked()||ReceiptUntil(*_session.get())==0)return false;
		const auto &p=_session->settings().clipsPreferences();
		return p.clipsTab&&p.preload&&p.startupPreload&&p.videoCacheMB>0;
	}
	base::weak_ptr<Window::SessionController> _controller;
	base::weak_ptr<Main::Session> _session;
	QPointer<MediaCache> _cache;
	FeedSession _feed;
	qsizetype _pending=0;
	bool _started=false,_stopped=false;
};
struct AccountCache final : QObject {
	explicit AccountCache(Main::Session &session):owner(session){
		owner.settings().clipsPreferencesValue()|rpl::on_next([this](const Preferences &p){
			data.configurePhotos(p.smallCache);
			data.configure(p.videoCacheMB,p.preload);
			if(!p.preload||!p.clipsTab||!p.startupPreload||p.videoCacheMB<=0)stopStartup();
		}, lifetime);
		Core::App().domain().activeSessionChanges()|rpl::on_next([this](Main::Session *s){
			if(s!=&owner)revoke();
		},lifetime);
		Core::App().passcodeLockValue()|rpl::on_next([this](bool locked){if(locked)revoke();},lifetime);
		expiry.setSingleShot(true);
		connect(&expiry,&QTimer::timeout,this,[this]{revoke();});
	}
	void stopStartup(){if(startup)startup->stop();}
	void revoke(){expiry.stop();stopStartup();data.setAccess(0);}
	void permit(qint64 verified){
		const auto until=std::min(verified,ReceiptUntil(owner)),now=QDateTime::currentSecsSinceEpoch();
		if(until<=now||Core::App().passcodeLocked()){revoke();return;}
		data.setAccess(until);
		expiry.start(int(std::clamp<qint64>((until-now)*1000,1,86400000)));
	}
	Main::Session &owner;
	MediaCache data;
	QTimer expiry;
	QPointer<Startup> startup;
	rpl::lifetime lifetime;
	bool launchAttempt=false;
};
std::map<Main::Session*,std::unique_ptr<AccountCache>>&Registry(){static std::map<Main::Session*,std::unique_ptr<AccountCache>> map;return map;}
AccountCache &Ensure(Main::Session &s) {
	auto it=Registry().find(&s);
	if(it==Registry().end()){
		it=Registry().emplace(&s,std::make_unique<AccountCache>(s)).first;
		s.lifetime().add([p=&s]{Registry().erase(p);});
	}
	return *it->second;
}
} // namespace
MediaCache *AccountMediaCache(Main::Session &s){return &Ensure(s).data;}
void SetCacheAccess(Main::Session &s,qint64 until){
	if(until>0){Ensure(s).permit(until);return;}
	auto it=Registry().find(&s);
	if(it!=Registry().end())it->second->revoke();
}
void ClearMediaCache(Main::Session &s){
	CancelChatCovers(s);
	auto it=Registry().find(&s);
	if(it!=Registry().end()){it->second->stopStartup();it->second->data.clear();}
}
void CancelMediaWarm(Main::Session &s){
	auto it=Registry().find(&s);
	if(it!=Registry().end()){it->second->stopStartup();it->second->data.cancelWarm();}
}
void StartMediaWarmup(not_null<Window::SessionController*> c){
	auto &s=c->session();
	const auto &p=s.settings().clipsPreferences();
	if(!p.clipsTab||!p.preload||!p.startupPreload||p.videoCacheMB==0||Core::App().passcodeLocked()||!ReceiptUntil(s))return;
	auto &state=Ensure(s);
	if(state.launchAttempt||state.startup)return;
	state.launchAttempt=true;
	state.startup=new Startup(&state,c,&state.data);
	// Avoid entering Telegram during construction of SessionController and its window.
	QTimer::singleShot(0,state.startup,[job=state.startup]{if(job)job->start();});
}
} // namespace Pawlygram::Clips
