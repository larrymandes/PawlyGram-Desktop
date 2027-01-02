// PawlyGram Desktop checked-range cache: synthetic responses only, no network.
#include "pawlygram/clips_cache.h"
#include <QtCore/QBuffer>
#include <QtCore/QCoreApplication>
#include <QtCore/QEventLoop>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace Pawlygram::Clips;
namespace {
int Checks=0;
#define CHECK(e) do{++Checks;if(!(e)){std::fprintf(stderr,"line %d: %s\n",__LINE__,#e);std::exit(1);}}while(false)
struct Answer {QByteArray data,span,mime="video/mp4",tag="tag",cache;bool delay=false;};
class Reply final : public QNetworkReply {
public:
	Reply(QNetworkRequest req,Answer a,QObject *parent):QNetworkReply(parent),bytes(std::move(a.data)){
		setRequest(req);setUrl(req.url());setAttribute(QNetworkRequest::HttpStatusCodeAttribute,a.span.isEmpty()?200:206);
		setRawHeader("Content-Range",a.span);setRawHeader("Content-Type",a.mime);setRawHeader("ETag",a.tag);setRawHeader("Cache-Control",a.cache);
		open(QIODevice::ReadOnly);
		if(!a.delay)QTimer::singleShot(0,this,[this]{complete();});
	}
	void complete(){if(isFinished())return;Q_EMIT readyRead();if(!isFinished()){setFinished(true);Q_EMIT finished();}}
	void abort() override{if(isFinished())return;setError(OperationCanceledError,QStringLiteral("cancelled"));setFinished(true);Q_EMIT finished();}
	qint64 bytesAvailable()const override{return bytes.size()-pos+QNetworkReply::bytesAvailable();}
protected:
	qint64 readData(char *p,qint64 want)override{
		auto n=std::min<qint64>(want,bytes.size()-pos);if(n>0)std::memcpy(p,bytes.constData()+pos,n);pos+=n;return n?n:-1;
	}
private:QByteArray bytes;qint64 pos=0;
};
class Network final:public QNetworkAccessManager{
public:
	QList<Answer> responses;QList<QNetworkRequest> sent;QPointer<Reply> last;
protected:
	QNetworkReply *createRequest(Operation,const QNetworkRequest &req,QIODevice*)override{
		CHECK(!responses.isEmpty());sent.push_back(req);last=new Reply(req,responses.takeFirst(),this);return last;
	}
};
void drain(){for(int i=0;i<20;++i)QCoreApplication::processEvents(QEventLoop::AllEvents);}
QUrl url(QString s){return QUrl(QStringLiteral("https://v1.tiktokcdn.com/")+s);}
MediaBytes piece(QUrl key,QByteArray bytes,qint64 total=1000){return {bytes,total,key,"tag","video/mp4",false};}
void test(){
	qint64 now=100;Network net;MediaCache cache([&]{return now;},&net);
	const auto key=url(QStringLiteral("one?signed=A")),other=url(QStringLiteral("one?signed=B"));
	const auto range=ByteSpan{0,4};QObject scope;int count=0;MediaBytes got;
	auto fetch=[&](QUrl link,ByteSpan span){cache.fetch(&net,&scope,link,link,span,1024*1024,{},[&](MediaBytes b){++count;got=std::move(b);});drain();};
	cache.warm(key);fetch(key,range);CHECK(!got.total&&count==1&&net.sent.isEmpty()&&cache.byteCount()==0);
	cache.setAccess(1000);CHECK(cache.permitted()&&cache.warmingAllowed());
	// Warm and active playback join the same asynchronous 512-KiB reader.
	net.responses.push_back({QByteArray(524288,'x'),"bytes 0-524287/700000","video/mp4","tag","",true});
	cache.warm(key);cache.warm(key);drain();
	CHECK(net.sent.size()==1&&net.sent.front().rawHeader("Range")=="bytes=0-524287");
	CHECK(net.sent.front().attribute(QNetworkRequest::CacheLoadControlAttribute).toInt()==QNetworkRequest::AlwaysNetwork
		&&!net.sent.front().attribute(QNetworkRequest::CacheSaveControlAttribute).toBool());
	fetch(key,{131072,131072});CHECK(count==1&&net.sent.size()==1);
	net.last->complete();drain();
	CHECK(count==2&&got.data==QByteArray(131072,'x')&&got.total==700000&&cache.byteCount()==524288);
	fetch(key,range);CHECK(count==3&&got.data=="xxxx"&&net.sent.size()==1);
	CHECK(!cache.lookup(other,range,{})&&!cache.lookup(key,range,"another")&&!cache.lookup(key,{524286,4},{}));
	CHECK(!cache.lookup(key,{0,0},{})&&!cache.lookup(key,{-1,1},{}));
	// A genuine second network range populates the LRU and survives seeks.
	net.responses.push_back({"abcd","bytes 524288-524291/700000","video/mp4","tag","",false});
	fetch(key,{524288,4});CHECK(count==4&&got.data=="abcd"&&cache.byteCount()==524292);
	fetch(key,{524289,2});CHECK(count==5&&got.data=="bc"&&net.sent.size()==2);
	// A changed entity must never splice bytes from the previous stream.
	auto replacement=piece(key,"yyyy",2048);replacement.validator="new";cache.insert(key,0,replacement,cache.generation());
	CHECK(cache.byteCount()==4&&cache.lookup(key,range,"new")->data=="yyyy"&&!cache.lookup(key,{524288,1},{}));
	auto bad=piece(other,"tt");
	bad.mime="text/html";cache.insert(other,0,bad,cache.generation());CHECK(!cache.lookup(other,{0,1},{}));
	bad.mime="video/mp4";bad.noStore=true;cache.insert(other,0,bad,cache.generation());CHECK(!cache.lookup(other,{0,1},{}));
	bad.noStore=false;cache.insert(other,-1,bad,cache.generation());cache.insert(other,999,bad,cache.generation());CHECK(!cache.lookup(other,{0,1},{}));
	const auto gen=cache.generation();cache.clear();CHECK(cache.byteCount()==0&&cache.generation()!=gen);
	cache.insert(other,0,bad,gen);CHECK(!cache.lookup(other,{0,1},{}));
	for(int mb:{8,24,48}){
		cache.configure(mb,true);cache.clear();
		auto blob=QByteArray(1024*1024,'z'); // immutable shared test payload; logical range sizes remain exact.
		for(int i=0;i<mb+4;++i){
			const auto k=url(QString::number(i));cache.insert(k,0,piece(k,blob,blob.size()),cache.generation());
			CHECK(cache.byteCount()<=qint64(mb)*1024*1024);
		}
		CHECK(cache.clipCount()==mb&&!cache.lookup(url(QStringLiteral("0")),range,{}));
		auto touched=url(QStringLiteral("4"));CHECK(cache.lookup(touched,range,{}));
		cache.insert(other,0,piece(other,blob,blob.size()),cache.generation());
		CHECK(cache.lookup(touched,range,{})&&!cache.lookup(url(QStringLiteral("5")),range,{}));
	}
	cache.clear();cache.configure(8,true);
	for(int i=0;i<165;++i){auto k=url(QString::number(i));cache.insert(k,0,piece(k,"z"),cache.generation());}
	CHECK(cache.clipCount()==160&&cache.byteCount()==160);
	cache.configure(0,true);CHECK(cache.byteCount()==0&&!cache.warmingAllowed()&&cache.permitted());
	net.responses.push_back({"zero","bytes 0-3/4","video/mp4","tag","",false});fetch(other,range);CHECK(got.data=="zero"&&cache.byteCount()==0);
	cache.configure(24,false);CHECK(!cache.warmingAllowed());
	const auto before=net.sent.size();cache.warm(other);drain();CHECK(net.sent.size()==before);
	cache.configure(24,true);net.responses.push_back({"defer","bytes 0-4/5","video/mp4","tag","",true});
	cache.warm(other);drain();auto pending=net.last;CHECK(pending);cache.configure(24,false);drain();CHECK(!pending&&cache.byteCount()==0);
	cache.configure(24,true);net.responses.push_back({"late","bytes 0-3/4","video/mp4","tag","",true});
	fetch(other,range);pending=net.last;const auto waiting=count;CHECK(pending);cache.setAccess(0);drain();CHECK(!pending&&count==waiting&&cache.byteCount()==0&&!cache.permitted());
	cache.setAccess(1000);const auto signedKey=url(QStringLiteral("a?expire=105"));
	cache.insert(signedKey,0,piece(signedKey,"ok"),cache.generation());CHECK(cache.lookup(signedKey,{0,2},{}));
	now=106;CHECK(!cache.lookup(signedKey,{0,2},{}));
	cache.insert(other,0,piece(other,"ok"),cache.generation());now=1001;CHECK(!cache.permitted()&&!cache.lookup(other,{0,2},{}));
	MediaCache second([&]{return now;},&net);second.setAccess(2000);CHECK(!second.lookup(other,{0,2},{})&&second.byteCount()==0);
}
void photos(){
	qint64 now=100;Network net;MediaCache cache([&]{return now;},&net);
	QObject scope;QImage image(1024,1024,QImage::Format_ARGB32_Premultiplied);
	image.fill(qRgb(19,31,71));QByteArray data;QBuffer out(&data);CHECK(out.open(QIODevice::WriteOnly));CHECK(image.save(&out,"PNG"));out.close();
	int count=0;QImage got;bool retained=false;
	auto request=[&](QUrl key,int pages=1,bool warm=false){cache.fetchPhoto(&scope,key,pages,warm,[&](QImage frame,bool keep){++count;got=frame;retained=keep;});drain();};
	auto respond=[&](bool held=false,QByteArray hdr={}){net.responses.push_back({data,{},"image/png",{},hdr,held});};
	const auto key=url(QStringLiteral("photo1?expire=300"));int last=0;
	request(key);CHECK(count==1&&got.isNull()&&net.sent.isEmpty());
	cache.setAccess(1000);respond();request(key);CHECK(count==2&&got==image&&retained&&cache.photoBytes()==image.sizeInBytes());
	request(key,100);auto small=cache.albumTarget(100);CHECK(count==3&&net.sent.size()==1&&got.width()<=small.width()&&got.height()<=small.height());
	for(int pages=1;pages<=100;++pages){const auto b=cache.albumTarget(pages);CHECK(qint64(b.width())*b.height()*pages*4<=64*1024*1024);}
	auto token=QPointer<QObject>(cache.retentionLifetime());cache.configurePhotos(true);CHECK(!token&&cache.photoBytes()<=5*1024*1024);
	for(int pages=1;pages<=100;++pages){const auto b=cache.albumTarget(pages);CHECK(qint64(b.width())*b.height()*pages*4<=32*1024*1024);}
	respond();request(url(QStringLiteral("photo2")));CHECK(cache.photoBytes()==image.sizeInBytes());
	respond();request(key);CHECK(net.sent.size()==3&&got==image);
	cache.configurePhotos(false);
	for(int i=0;i<5;++i){respond();request(url(QString::number(i)));CHECK(cache.photoBytes()<=16*1024*1024);}
	CHECK(cache.photoBytes()==16*1024*1024);token=cache.retentionLifetime();cache.clear();CHECK(!cache.photoBytes()&&!token);
	respond(false,"no-store");request(key);CHECK(got==image&&!retained&&cache.photoBytes()==0);
	net.responses.push_back({"<html>",{},"text/html",{}, {},false});request(key);CHECK(got.isNull()&&!retained);
	// Warmup and the active gallery share one original image even at different page budgets.
	auto shared=url(QStringLiteral("shared"));respond(true);last=count;auto sent=net.sent.size();
	cache.warmGallery(shared,100);drain();request(shared);CHECK(count==last&&net.sent.size()==sent+1);
	cache.configure(24,false);CHECK(net.last);net.last->complete();drain();CHECK(count==last+1&&got==image&&retained);
	cache.configure(24,true);cache.clear();
	// Clearing before the event loop starts the scheduled transfer must not start a later request.
	sent=net.sent.size();cache.warmGallery(url(QStringLiteral("not-started")),3);cache.clear();drain();CHECK(net.sent.size()==sent);
	respond(true);request(key,2,true);last=count;auto pending=net.last;CHECK(pending);cache.configure(24,false);drain();
	CHECK(!pending&&count==last&&!cache.photoBytes());
	cache.configure(24,true);respond(true);request(key);pending=net.last;last=count;CHECK(pending);cache.setAccess(0);drain();
	CHECK(!pending&&count==last&&!cache.photoBytes());
	cache.setAccess(1000);now=301;last=net.sent.size();request(key);CHECK(got.isNull()&&net.sent.size()==last);
	respond(true);request(url(QStringLiteral("clear-while-open")));CHECK(net.last);cache.clear();net.last->complete();drain();
	CHECK(got==image&&!retained&&!cache.photoBytes());
}

} // namespace
int main(int argc,char **argv){QCoreApplication app(argc,argv);test();photos();std::printf("%d account media-range cache checks passed\n",Checks);}

