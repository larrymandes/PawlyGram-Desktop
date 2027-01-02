// Offscreen Qt interaction with the actual grid widget. Startup is offline:
// fixture metadata and locally drawn covers are injected at the I/O boundary.
#include "pawlygram/clips_grid.h"
#include "pawlygram/clips_media_request.h"
#include <QtCore/QBuffer>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtGui/QImage>
#include <QtWidgets/QApplication>
#include <QtWidgets/QScrollBar>
#include <QtCore/QEventLoop>
#include <QtGui/QMouseEvent>
#include <cassert>
namespace {
void wait(int ms) { QEventLoop loop; QTimer::singleShot(ms,&loop,&QEventLoop::quit); loop.exec(); }
int opened=0,active=0,peak=0,covers=0;
QByteArray png;
}
namespace Pawlygram::Clips {
bool IsMediaUrl(const QUrl &url) { return url.host()==QStringLiteral("fixture.invalid"); }
void ResolvePost(const QUrl &post,QObject *context,std::function<void(Page)> done) {
	++opened; ++active; peak=std::max(peak,active);
	QPointer<QObject> alive(context);
	QTimer::singleShot(1,qApp,[=] {
		--active; if(!alive) return;
		Clip clip; clip.id=post.path().mid(1); clip.author=QStringLiteral("Creator ")+clip.id; clip.caption=QStringLiteral("Caption ")+clip.id; clip.cover=post;
		Page page; page.clips.push_back(clip); done(page);
	});
}
void FetchMedia(QNetworkAccessManager*,QObject *context,QUrl url,std::optional<ByteSpan>,qint64,
		QByteArray,std::function<void(MediaBytes)> done) {
	++covers; QTimer::singleShot(1,context,[=]{MediaBytes r; r.data=png; r.finalUrl=url; done(std::move(r));});
}
}
int main(int argc,char **argv) {
	#ifndef Q_OS_WIN
	qputenv("QT_QPA_PLATFORM","offscreen");
#endif
	QApplication app(argc,argv);
	QImage picture(6,9,QImage::Format_RGB32); picture.fill(Qt::green);
	QBuffer buffer(&png); assert(buffer.open(QIODevice::WriteOnly)); assert(picture.save(&buffer,"PNG"));
	using namespace Pawlygram::Clips;
	ClipGrid grid(nullptr,QStringLiteral("Clip %1")); bool permitted=false; grid.allowed=[&]{return permitted;};
	grid.resize(385,495); grid.show(); QApplication::processEvents();
	GridSnapshot snapshot;
	for(int i=1;i<=27;++i) {
		GridEntry row; row.key=QString::number(i); row.post=QUrl(QStringLiteral("https://fixture.invalid/")+row.key);
		snapshot.entries.push_back(row);
	}
	grid.updateRows(snapshot,true); wait(70);
	assert(!opened && grid.count()==0);
	snapshot.permitted=permitted=true; grid.updateRows(snapshot,false); wait(80);
	assert(grid.count()==27 && opened==0);
	QString chosen; grid.selected=[&](QString key) { chosen=key; };
	const auto first=grid.visualItemRect(grid.item(0)).center();
	const auto global = grid.viewport()->mapToGlobal(first);
	QMouseEvent press(QEvent::MouseButtonPress,first,global,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
	QMouseEvent release(QEvent::MouseButtonRelease,first,global,Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
	QApplication::sendEvent(grid.viewport(),&press); QApplication::sendEvent(grid.viewport(),&release); assert(chosen==QStringLiteral("1"));
	int rejected=0;
	grid.accept=[&](const QString &row,const Clip &c) { assert(row==c.id); if(c.id==QStringLiteral("2")) {++rejected;return false;} return true; };
	grid.updateRows(snapshot,true); wait(550);
	assert(opened>0 && opened<grid.count() && peak<=2 && rejected==1 && covers==opened-1);
	assert(!grid.cached(QStringLiteral("2")) && grid.item(1)->icon().isNull());
	assert(grid.cached(QStringLiteral("1")).has_value() && !grid.item(0)->icon().isNull());
	const auto thumb=grid.iconSize(); grid.resize(222,310); QApplication::processEvents();
	assert(grid.iconSize().isValid() && grid.iconSize()!=thumb);
	grid.scrollToItem(grid.item(26), QAbstractItemView::PositionAtBottom); wait(400);
	assert(grid.cached(QStringLiteral("27")).has_value());
	int pages=0; grid.more=[&]{++pages;};
	snapshot.hasMore=true; grid.updateRows(snapshot,true); wait(160);
	assert(pages==1);
	// A repeated permitted snapshot may extend without losing exact key/cover.
	GridEntry extra; extra.key=QStringLiteral("28"); extra.post=QUrl(QStringLiteral("https://fixture.invalid/28"));
	snapshot.entries.push_back(extra); snapshot.hasMore=false;
	grid.updateRows(snapshot,true); assert(grid.count()==28 && grid.cached(QStringLiteral("27")));
	permitted=false; snapshot.permitted=false; const int stopped=opened;
	grid.updateRows(snapshot,true); wait(100);
	assert(!grid.count() && !grid.cached(QStringLiteral("27")) && opened==stopped);
}
