// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_cache.h"

#include "pawlygram/clips_domain.h"
#include <QtCore/QBuffer>
#include <QtCore/QDateTime>
#include <QtGui/QImageReader>
#include <cmath>
#include <QtCore/QHash>
#include <QtCore/QSet>
#include <QtCore/QTimer>
#include <QtCore/QUrlQuery>
#include <QtNetwork/QNetworkAccessManager>
#include <algorithm>
#include <list>
#include <utility>
#include <vector>

namespace Pawlygram::Clips {
namespace {
constexpr qint64 kLifetime = 15 * 60;
constexpr qint64 kPreroll = 512 * 1024;
constexpr qint64 kMaxTotal = 1024LL * 1024 * 1024;
qint64 UrlExpiry(const QUrl &url,qint64 fallback) {
	auto p = QUrlQuery(url);
	for (const auto &name : { QStringLiteral("expire"), QStringLiteral("expires") }) {
		bool ok = false;
		auto t = p.queryItemValue(name).toLongLong(&ok);
		if (ok && t > 0) fallback = std::min(fallback,t);
	}
	return fallback;
}
} // namespace
struct MediaCache::Impl {
	struct Chunk {
		QUrl key;
		qint64 offset, expiry;
		MediaBytes media;
		qint64 end() const { return offset+media.data.size(); }
	};
	struct WarmRequest { QObject *job; std::vector<std::function<void()>> pending; };
	struct Photo { QUrl key; QImage image; qint64 expiry; };
	struct PhotoConsumer {
		QPointer<QObject> context;
		int pages;
		bool prefetch;
		std::function<void(QImage,bool)> done;
	};
	struct PhotoLoad { QObject *job; std::vector<PhotoConsumer> consumers; };
	QHash<QUrl,PhotoLoad> photoLoads;
	std::list<Photo> photos;
	qint64 photoBytes=0, photoLimit=16*1024*1024;
	std::unique_ptr<QObject> retention = std::make_unique<QObject>();
	void trimPhotos() {
		const auto t=now();
		for(auto i=photos.begin();i!=photos.end();) {
			if(i->expiry>t){ ++i; continue; }
			photoBytes-=i->image.sizeInBytes();i=photos.erase(i);
		}
		while(!photos.empty()&&(photoBytes>photoLimit||photos.size()>160)){
			photoBytes-=photos.front().image.sizeInBytes();photos.pop_front();
		}
	}
	Clock now;
	qint64 access=0, bytes=0, limit=24*1024*1024;
	bool preload=true;
	quint64 version=1,auth=1,warmEpoch=1;
	std::list<Chunk> chunks;
	QHash<QUrl,WarmRequest> warm;
	QNetworkAccessManager ownNetwork;
	QPointer<QNetworkAccessManager> warmNetwork;
	QSet<QObject*> reading, warmingPhotos;
	explicit Impl(Clock c, QNetworkAccessManager *n) : now(std::move(c)), warmNetwork(n ? n : &ownNetwork) {}
	void stopReading() { auto jobs=std::exchange(reading,{}); for(auto *job:jobs) delete job; }
	void evict() {
		const auto t=now();
		for (auto i=chunks.begin();i!=chunks.end();) {
			if(i->expiry<=t){bytes-=i->media.data.size();i=chunks.erase(i);}else ++i;
		}
		while(bytes>limit||chunks.size()>160){bytes-=chunks.front().media.data.size();chunks.pop_front();}
	}
};
MediaCache::MediaCache(Clock now,QNetworkAccessManager *warmNetwork) : _p(std::make_unique<Impl>(now ? std::move(now) : Clock([]{ return QDateTime::currentSecsSinceEpoch(); }), warmNetwork)) {}
MediaCache::~MediaCache(){_p->access=0;++_p->auth;_p->stopReading();cancelWarm();}
void MediaCache::configure(int mb,bool preload) {
	const auto next = mb==8||mb==24||mb==48 ? qint64(mb)*1024*1024 : 0;
	if (!_p->preload && !preload && next==_p->limit) return;
	const auto old=_p->limit;
	_p->preload=preload; _p->limit=next;
	if(!preload) cancelWarm();
	if(!next && old)clear();else _p->evict();
}
void MediaCache::setAccess(qint64 expiry) {
	if(expiry<=_p->now())expiry=0;
	if(!expiry){
		if(_p->access || !_p->chunks.empty() || !_p->warm.isEmpty()){_p->access=0;++_p->auth;_p->stopReading();clear();}
		return;
	}
	if(!permitted()){++_p->auth;_p->stopReading();clear();}
	_p->access=expiry;
}
void MediaCache::clear(){
	++_p->version;_p->chunks.clear();_p->bytes=0;
	_p->photos.clear();_p->photoBytes=0;
	_p->retention=std::make_unique<QObject>();
	cancelWarm();
}
void MediaCache::configurePhotos(bool small){
	const qint64 limit=(small?5:16)*1024*1024;
	if(limit==_p->photoLimit)return;
	_p->photoLimit=limit;
	// Existing full-size pinned album frames may exceed the new per-page bound.
	_p->retention=std::make_unique<QObject>();
	_p->trimPhotos();
}
qint64 MediaCache::photoBytes()const{return _p->photoBytes;}
QObject *MediaCache::retentionLifetime()const{return _p->retention.get();}
QSize MediaCache::albumTarget(int pages)const{
	const auto budget=(_p->photoLimit<=8*1024*1024?32.:64.)*1024*1024;
	const auto factor=std::min(1.,std::sqrt(budget/(std::max(1,pages)*1280.*1920.*4.)));
	// Round down to keep the sum of pinned 32bpp images within the budget.
	return {std::max(1,int(1280*factor)),std::max(1,int(1920*factor))};
}
void MediaCache::fetchPhoto(QObject *lifetime,QUrl url,int pages,bool prefetch,std::function<void(QImage,bool)> done){
	if(!lifetime||!done)return;
	const auto self=QPointer<MediaCache>(this);
	const auto auth=_p->auth, warmEpoch=_p->warmEpoch;
	QTimer::singleShot(0,lifetime,[=,fn=std::move(done)]() mutable {
		if(!self||!self->_p->warmNetwork||!self->permitted()||!IsMediaUrl(url)||self->_p->auth!=auth
			||UrlExpiry(url,self->_p->access)<=self->_p->now()||(prefetch&&(self->_p->warmEpoch!=warmEpoch||!self->warmingAllowed()))){fn({},false);return;}
		auto &p=*self->_p;
		p.trimPhotos();
		const auto bound=self->albumTarget(pages);
		const auto fit=[](QImage image,QSize box){
			return image.width()>box.width()||image.height()>box.height()
				? image.scaled(box,Qt::KeepAspectRatio,Qt::SmoothTransformation) : image;
		};
		for(auto i=p.photos.begin();i!=p.photos.end();++i) if(i->key==url){
			auto image=i->image;
			p.photos.splice(p.photos.end(),p.photos,i);
			fn(fit(std::move(image),bound),true);return;
		}
		auto load=p.photoLoads.find(url);
		const auto fresh=load==p.photoLoads.end();
		if(fresh){
			if(p.photoLoads.size()>=5){
				if(prefetch||p.warmingPhotos.isEmpty()){fn({},false);return;}
				delete *p.warmingPhotos.begin();
			}
			auto job=new QObject(self);
			load=p.photoLoads.insert(url,{job,{}});
			p.reading.insert(job);
			if(prefetch)p.warmingPhotos.insert(job);
			QObject::connect(job,&QObject::destroyed,self,[self,job,url]{
				if(!self)return;
				auto &p=*self->_p;
				p.reading.remove(job);p.warmingPhotos.remove(job);
				auto existing=p.photoLoads.find(url);
				if(existing!=p.photoLoads.end()&&existing->job==job)p.photoLoads.erase(existing);
			});
		}
		const auto job=load->job;
		if(!prefetch)p.warmingPhotos.remove(job);
		load->consumers.push_back({lifetime,pages,prefetch,std::move(fn)});
		QObject::connect(lifetime,&QObject::destroyed,job,[self,job,url,lifetime]{
			if(!self)return;
			auto &p=*self->_p;
			auto i=p.photoLoads.find(url);
			if(i==p.photoLoads.end()||i->job!=job)return;
			std::erase_if(i->consumers,[=](const auto &c){return !c.context||c.context==lifetime;});
			if(i->consumers.empty()){delete job;return;}
			if(std::all_of(i->consumers.begin(),i->consumers.end(),[](const auto &c){return c.prefetch;}))p.warmingPhotos.insert(job);
		});
		if(!fresh)return;
		const auto version=p.version;
		FetchMedia(p.warmNetwork,job,url,std::nullopt,20000000,{},[=](MediaBytes response) mutable {
			if(!self)return;
			auto &p=*self->_p;
			auto i=p.photoLoads.find(url);
			if(i==p.photoLoads.end()||i->job!=job)return;
			auto consumers=std::move(i->consumers);
			p.photoLoads.erase(i);p.reading.remove(job);p.warmingPhotos.remove(job);
			job->deleteLater();
			QImage decoded;
			const auto expiry=UrlExpiry(response.finalUrl,UrlExpiry(url,std::min(p.access,p.now()+kLifetime)));
			if(self->permitted()&&p.auth==auth&&expiry>p.now()&&!response.data.isEmpty()
				&&(response.mime.isEmpty()||response.mime.startsWith("image/")||response.mime=="application/octet-stream")){
				QBuffer source(&response.data);source.open(QIODevice::ReadOnly);
				QImageReader reader(&source);reader.setAutoTransform(true);
				const auto size=reader.size();
				if(size.isValid()&&!size.isEmpty()&&qint64(size.width())*size.height()<=64000000){
					QSize target;
					for(const auto &c:consumers)if(c.context)target=target.expandedTo(self->albumTarget(c.pages));
					if(reader.transformation()&QImageIOHandler::TransformationRotate90)target.transpose();
					if(size.width()>target.width()||size.height()>target.height())reader.setScaledSize(size.scaled(target,Qt::KeepAspectRatio));
					decoded=reader.read().convertToFormat(QImage::Format_ARGB32_Premultiplied);
				}
			}
			const auto retain=version==p.version&&!response.noStore&&!decoded.isNull();
			if(retain&&decoded.sizeInBytes()<=p.photoLimit){
				p.photos.push_back({url,decoded,expiry});p.photoBytes+=decoded.sizeInBytes();p.trimPhotos();
			}
			// A consumer can synchronously close every view or revoke the account.
			for(auto &c:consumers){
				if(!self||!c.context)continue;
				if(!self->permitted()||p.auth!=auth||(c.prefetch&&!self->warmingAllowed())){c.done({},false);continue;}
				c.done(fit(decoded,self->albumTarget(c.pages)),retain&&version==p.version);
			}
		});
	});
}
void MediaCache::warmGallery(const QUrl &first,int pages){
	if(!warmingAllowed()||!IsMediaUrl(first)||_p->photoLoads.contains(first))return;
	fetchPhoto(this,first,pages,true,[](QImage,bool){});
}
void MediaCache::cancelWarm(){
	++_p->warmEpoch;
	auto photos=std::exchange(_p->warmingPhotos,{});
	for(auto *job:photos)delete job;
	auto general=std::exchange(_p->warm,{});
	for(auto &r:general) {
		delete r.job;
		for(auto &fn:r.pending)QTimer::singleShot(0,this,std::move(fn));
	}
}
bool MediaCache::permitted() const {return _p->access>_p->now();}
bool MediaCache::warmingAllowed()const{return permitted()&&_p->preload&&_p->limit>0;}
qint64 MediaCache::byteCount()const{return _p->bytes;}
int MediaCache::clipCount()const{QSet<QUrl> ids;for(const auto &c:_p->chunks)ids.insert(c.key);return int(ids.size());}
quint64 MediaCache::generation()const{return _p->version;}
std::optional<MediaBytes> MediaCache::lookup(const QUrl &key,ByteSpan range,const QByteArray &validator) {
	if(!permitted()||!_p->limit||range.offset<0||range.offset>=kMaxTotal||range.length<=0||range.length>1024*1024)return {};
	_p->evict();
	for(auto i=_p->chunks.rbegin();i!=_p->chunks.rend();++i) {
		if(i->key!=key||i->offset>range.offset||range.offset>=i->end()||(!validator.isEmpty()&&validator!=i->media.validator)) continue;
		const auto end=std::min(range.offset+range.length,i->media.total);
		// The Telegram decoder wants a complete part, or the real EOF.
		if(end>i->end())continue;
		auto out=i->media;
		out.data=i->media.data.mid(range.offset-i->offset,end-range.offset);
		_p->chunks.splice(_p->chunks.end(),_p->chunks,std::prev(i.base()));
		return out;
	}
	return {};
}
void MediaCache::insert(const QUrl &key,qint64 offset,const MediaBytes &v,quint64 ticket){
	if(ticket!=_p->version||!permitted()||!IsMediaUrl(key)||!IsMediaUrl(v.finalUrl)||v.noStore
		||(v.mime!="video/mp4"&&v.mime!="application/octet-stream")||v.data.isEmpty()||v.data.size()>_p->limit
		||offset<0||v.total<v.data.size()||v.total>kMaxTotal||offset>v.total-v.data.size())return;
	const auto now=_p->now(),end=offset+v.data.size();
	const auto expiry=UrlExpiry(v.finalUrl,UrlExpiry(key,std::min(_p->access,now+kLifetime)));
	if(expiry<=now)return;
	for(auto i=_p->chunks.begin();i!=_p->chunks.end();) {
		if(i->key!=key){++i;continue;}
		const auto changed=i->media.total!=v.total||i->media.validator!=v.validator;
		const auto contained=i->offset>=offset&&i->end()<=end;
		if(changed||contained||i->expiry<=now){_p->bytes-=i->media.data.size();i=_p->chunks.erase(i);continue;}
		if(i->offset<=offset&&i->end()>=end)return;
		++i;
	}
	_p->chunks.push_back({key,offset,expiry,v});_p->bytes+=v.data.size();_p->evict();
}
void MediaCache::fetch(QNetworkAccessManager *manager,QObject *lifetime,const QUrl &key,const QUrl &networkUrl,ByteSpan range,
		qint64 limit,QByteArray validator,std::function<void(MediaBytes)> done){
	if(!manager||!lifetime||!done)return;
	const auto self=QPointer<MediaCache>(this);
	const auto version=_p->version,auth=_p->auth;
	auto begin=[=,manager=QPointer<QNetworkAccessManager>(manager),context=QPointer<QObject>(lifetime),fn=std::move(done)]() mutable {
		if(!context||!manager)return;
		if(!self||!self->permitted()||auth!=self->_p->auth){fn({});return;}
		if(auto cached=self->lookup(key,range,validator)){fn(std::move(*cached));return;}
		auto *job=new QObject(context);
		self->_p->reading.insert(job);
		QObject::connect(job,&QObject::destroyed,self,[self,job]{if(self)self->_p->reading.remove(job);});
		FetchMedia(manager,job,networkUrl,range,limit,validator,[job,self,version,auth,key,offset=range.offset,fn=std::move(fn)](MediaBytes result) mutable {
			if(self)self->_p->reading.remove(job);
			job->deleteLater();
			if(!self||!self->permitted()||auth!=self->_p->auth){fn({});return;}
			if(!result.data.isEmpty())self->insert(key,offset,result,version);
			fn(std::move(result));
		});
	};
	if(warmingAllowed() && range.offset>=0 && range.offset<kPreroll && range.length>0 && range.length<=kPreroll-range.offset){
		auto warm=_p->warm.find(key);
		if(warm!=_p->warm.end()){warm->pending.push_back(std::move(begin));return;}
	}
	QTimer::singleShot(0,lifetime,std::move(begin));
}
void MediaCache::warm(const QUrl &url){
	if(!_p->warmNetwork||!warmingAllowed()||!IsMediaUrl(url)||_p->warm.size()>=2||_p->warm.contains(url)||lookup(url,{0,1},{}))return;
	const auto version=_p->version;
	auto job=new QObject(this);
	_p->warm.insert(url,{job,{}});
	FetchMedia(_p->warmNetwork,job,url,ByteSpan{0,kPreroll},kPreroll,{},[this,url,job,version](MediaBytes result){
		auto i=_p->warm.find(url);
		if(i==_p->warm.end()||i->job!=job)return;
		auto waiting=std::move(i->pending);
		_p->warm.erase(i);
		job->deleteLater();
		insert(url,0,result,version);
		for(auto &fn:waiting)QTimer::singleShot(0,this,std::move(fn));
	});
}
} // namespace Pawlygram::Clips

