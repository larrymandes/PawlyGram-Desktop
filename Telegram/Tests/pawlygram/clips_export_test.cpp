// Local file tests of the real atomic media exporter. Only the HTTP response
// is substituted. Frames are drawn here and contain no external media.
#include "pawlygram/clips_export.h"
#include "pawlygram/clips_media_request.h"
#include <QtCore/QBuffer>
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QEventLoop>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <QtGui/QImage>
#include <cassert>
namespace {
QList<Pawlygram::Clips::MediaBytes> responses;
int requests = 0;
std::function<void()> onFetch;
QByteArray read(QString path) { QFile f(path); assert(f.open(QIODevice::ReadOnly)); return f.readAll(); }
void put(QString path, QByteArray data) { QFile f(path); assert(f.open(QIODevice::WriteOnly)); assert(f.write(data)==data.size()); }
}
namespace Pawlygram::Clips {
void FetchMedia(QNetworkAccessManager*,QObject *context,QUrl url,std::optional<ByteSpan>,
		qint64,QByteArray,std::function<void(MediaBytes)> done) {
	++requests; assert(IsMediaUrl(url)); assert(!responses.isEmpty());
	auto v=responses.takeFirst(); v.finalUrl=url;
	QTimer::singleShot(0,context,[v,done] {
		if(onFetch) onFetch();
		done(v);
	});
}
}
using namespace Pawlygram::Clips;
bool save(Clip clip,int slide,bool album,const QString &path,bool &allowed) {
	QEventLoop loop; int callbacks=0; bool result=false;
	auto job=SaveMedia(clip,slide,album,path,[&] { return allowed; },[&](bool ok) {
		++callbacks; result=ok; loop.quit();
	});
	QTimer::singleShot(3000,&loop,&QEventLoop::quit);
	loop.exec(); assert(callbacks==1); return result;
}
int main(int argc,char **argv) {
	QCoreApplication app(argc,argv);
	QTemporaryDir temp; assert(temp.isValid()); QDir dir(temp.path());
	QImage frame(3,5,QImage::Format_RGB32); frame.fill(QColor(192,17,68));
	QByteArray png; QBuffer stream(&png); assert(stream.open(QIODevice::WriteOnly)); assert(frame.save(&stream,"PNG"));
	Clip c; c.id=QStringLiteral("123456"); c.canSave=true;
	const auto url=QUrl(QStringLiteral("https://v1.tiktokcdn.com/example"));
	c.photos={url,url}; const auto dest=dir.filePath(QStringLiteral("one.png"));
	bool allowed=true;
	responses={{png}}; assert(save(c,1,false,dest,allowed)); assert(QImage(dest).size()==QSize(3,5));
	put(dest,"previous"); responses={{QByteArray("not a photo")}};
	assert(!save(c,1,false,dest,allowed)); assert(read(dest)=="previous");
	responses={{png},{png}}; assert(save(c,0,true,temp.path(),allowed));
	assert(QImage(dir.filePath(QStringLiteral("PawlyGram-123456/001.png"))).size()==QSize(3,5));
	assert(QImage(dir.filePath(QStringLiteral("PawlyGram-123456/002.png"))).pixelColor(1,2)==QColor(192,17,68));
	responses={{png},{png}}; assert(save(c,0,true,temp.path(),allowed));
	assert(dir.exists(QStringLiteral("PawlyGram-123456-2/002.png")));
	auto before=dir.entryList(QDir::AllEntries|QDir::Hidden|QDir::NoDotAndDotDot);
	responses={{png},{QByteArray("not media")}}; assert(!save(c,0,true,temp.path(),allowed));
	assert(dir.entryList(QDir::AllEntries|QDir::Hidden|QDir::NoDotAndDotDot)==before);
	auto count=requests; c.canSave=false; assert(!save(c,0,false,dest,allowed)); assert(count==requests);
	c.canSave=true; allowed=false; assert(!save(c,0,false,dest,allowed)); assert(count==requests);
	allowed=true; responses={{png}}; onFetch=[&]{allowed=false;}; assert(!save(c,0,false,dest,allowed)); assert(read(dest)=="previous");
	onFetch={}; allowed=true; assert(!save(c,2,false,dest,allowed));
	c.photos.clear(); c.media=url; const auto video=dir.filePath(QStringLiteral("clip.mp4"));
	const QByteArray head=QByteArray::fromHex("000000186674797069736f6d");
	responses={{head,16,url,"revision"},{QByteArray("TAIL"),16,url,"revision"}};
	assert(save(c,0,false,video,allowed)); assert(read(video)==head+"TAIL");
	responses={{QByteArray("wrong content")}}; assert(!save(c,0,false,video,allowed)); assert(read(video)==head+"TAIL");
	responses={{head,16,url,"revision"},{QByteArray("TAIL"),17,url,"revision"}};
	assert(!save(c,0,false,video,allowed)); assert(read(video)==head+"TAIL");
	int invoked=0; const auto sent=requests;
	auto cancel=SaveMedia(c,0,false,video,[&]{return true;},[&](bool){++invoked;});
	cancel.reset(); QCoreApplication::processEvents(); assert(!invoked && requests==sent);
}
