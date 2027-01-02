// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_grid.h"
#include "pawlygram/clips_media_request.h"
#include <algorithm>
#include <QtCore/QSet>
#include <QtCore/QHash>
#include <QtGui/QIcon>
#include <QtGui/QPixmap>

#include <QtCore/QBuffer>
#include <QtCore/QTimer>
#include <QtGui/QImageReader>
#include <QtNetwork/QNetworkAccessManager>
#include <QtWidgets/QScrollBar>

namespace Pawlygram::Clips {
struct ClipGrid::Private {
	Private(ClipGrid *list,QString label) : list(list), unnamed(std::move(label)) {
		refresh.setSingleShot(true);
		QObject::connect(&refresh, &QTimer::timeout, list, [this] { pump(); });
		QObject::connect(list->verticalScrollBar(),&QScrollBar::valueChanged,list,[this] { refresh.start(50); });
	}
	void stop() {
		++generation; networkScope.reset(); refresh.stop();
		working.clear(); loadingMore = false;
	}
	void plan() { if (list->isVisible()) refresh.start(30); }
	void pump() {
		if (!list->isVisible() || !list->allowed || !list->allowed() || !list->count()) return;
		int first = -1, last = -1;
		const auto v = list->viewport()->rect();
		// Item y coordinates are monotonic in this fixed, left-to-right
		// wrapped layout. Do not visit every earlier row on a deep scroll.
		int lo = 0, hi = list->count();
		while (lo < hi) {
			const auto mid=lo+(hi-lo)/2;
			if (list->visualItemRect(list->item(mid)).bottom() < v.top()) lo=mid+1; else hi=mid;
		}
		for (int i = lo; i != list->count(); ++i) {
			const auto tile = list->visualItemRect(list->item(i));
			if (tile.top() > v.bottom()) break;
			if (tile.intersects(v)) {
				if (first < 0) first = i;
				last = i;
			} else if (last >= 0) break;
		}
		if (first < 0) return;
		if (morePages && !loading && !loadingMore && list->count() - last <= 5 && list->more) {
			loadingMore = true; list->more(); return;
		}
		if (!preload) return;
		if (!networkScope) networkScope = std::make_unique<QObject>();
		for (auto i = first; i <= last && working.size() < 2; ++i) {
			const auto item = list->item(i);
			const auto key = item->data(Qt::UserRole).toString();
			if (working.contains(key) || completed.contains(key)) continue;
			auto url = item->data(Qt::UserRole+1).toUrl();
			working.insert(key);
			const auto token = generation;
			ResolvePost(url,networkScope.get(),[=,this](Page page) {
				if (token != generation || !list->allowed || !list->allowed() || i >= list->count()
					|| list->item(i)->data(Qt::UserRole).toString() != key) return;
				if (page.clips.isEmpty()) { finish(key,i); return; }
				const auto clip = std::move(page.clips.front());
				if (list->accept && !list->accept(key,clip)) { finish(key,i); return; }
				metadata.insert(key,clip);
				list->item(i)->setText(clip.author.isEmpty() ? clip.handle : clip.author);
				list->item(i)->setToolTip(clip.caption); list->item(i)->setData(Qt::AccessibleDescriptionRole,clip.caption);
				const auto cover = IsMediaUrl(clip.cover) ? clip.cover : clip.photos.value(0);
				if (!IsMediaUrl(cover)) { finish(key,i); return; }
				FetchMedia(&network,networkScope.get(),cover,std::nullopt,4 * 1024 * 1024,{},[=,this](MediaBytes result) {
					if (token != generation || !list->allowed || !list->allowed() || i >= list->count()
						|| list->item(i)->data(Qt::UserRole).toString() != key) return;
					QBuffer input(&result.data); input.open(QIODevice::ReadOnly);
					QImageReader reader(&input); reader.setAutoTransform(true);
					const auto size = reader.size();
					if (!size.isEmpty() && qint64(size.width())*size.height() <= 40000000) {
						reader.setScaledSize(size.scaled(QSize(256,320),Qt::KeepAspectRatio));
						const auto frame = reader.read();
						if (!frame.isNull()) list->item(i)->setIcon(QIcon(QPixmap::fromImage(frame)));
					}
					finish(key,i);
				});
			});
		}
	}
	void finish(const QString &key, int i) {
		working.remove(key); completed.insert(key,i); recent.push_back(key);
		// Scroll depth must not determine memory consumption.
		while (recent.size() > 64) {
			const auto old = recent.takeFirst();
			const int row = completed.take(old);
			metadata.remove(old);
			if (row >= 0 && row < list->count()) list->item(row)->setIcon({});
		}
		plan();
	}
	ClipGrid *list;
	QString unnamed;
	QNetworkAccessManager network;
	std::unique_ptr<QObject> networkScope;
	QSet<QString> working;
	QHash<QString,int> completed;
	QHash<QString,Clip> metadata;
	QStringList recent;
	QTimer refresh;
	quint64 generation = 0;
	bool preload = true, morePages = false, loading = false, loadingMore = false;
};
ClipGrid::ClipGrid(QWidget *parent, QString unnamed) : QListWidget(parent), _p(std::make_unique<Private>(this,std::move(unnamed))) {
	setViewMode(QListView::IconMode); setFlow(QListView::LeftToRight);
	setResizeMode(QListView::Adjust); setMovement(QListView::Static);
	setUniformItemSizes(true); setWrapping(true); setSpacing(4); setWordWrap(true);
	setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
	setSelectionMode(QAbstractItemView::SingleSelection);
	auto pick = [this](QListWidgetItem *item) {
		if (!item || !isVisible() || !allowed || !allowed()) return;
		if (selected) selected(item->data(Qt::UserRole).toString());
	};
	connect(this,&QListWidget::itemActivated,this,pick);
	connect(this,&QListWidget::itemClicked,this,pick);
}
ClipGrid::~ClipGrid() { _p->stop(); }
void ClipGrid::clearContent() {
	_p->stop(); _p->completed.clear(); _p->recent.clear(); _p->metadata.clear();
	clear();
}
void ClipGrid::updateRows(const GridSnapshot &snapshot, bool preload) {
	if (!snapshot.permitted) { clearContent(); return; }
	bool append = count() <= snapshot.entries.size();
	for (int i = 0; append && i < count(); ++i) {
		append = item(i)->data(Qt::UserRole).toString() == snapshot.entries[i].key;
	}
	if (!append) clearContent();
	for (auto i = count(); i < snapshot.entries.size(); ++i) {
		const auto &e = snapshot.entries[i];
		const auto label = !e.sender.isEmpty() ? e.sender
			: _p->unnamed.arg(i+1);
		auto tile = new QListWidgetItem(label,this); tile->setData(Qt::UserRole,e.key);
		tile->setData(Qt::UserRole+1,e.post); tile->setTextAlignment(Qt::AlignCenter);
	}
	_p->preload = preload; _p->morePages = snapshot.hasMore;
	_p->loading = snapshot.loading; _p->loadingMore = false; _p->plan();
}
std::optional<Clip> ClipGrid::cached(const QString &key) const {
	const auto i = _p->metadata.constFind(key);
	return i == _p->metadata.cend() ? std::nullopt : std::optional<Clip>(*i);
}
void ClipGrid::resizeEvent(QResizeEvent *e) {
	const auto width = std::max(70, viewport()->width());
	const auto columns = std::clamp(width/116, 2, 8);
	const auto w = std::clamp((width-4*(columns+1))/columns, 50, 180);
	setGridSize(QSize(w+3,w*5/4+34)); setIconSize(QSize(w-8,w*5/4));
	QListWidget::resizeEvent(e); _p->plan();
}
void ClipGrid::showEvent(QShowEvent *e) { QListWidget::showEvent(e); _p->plan(); }
void ClipGrid::hideEvent(QHideEvent *e) { _p->stop(); QListWidget::hideEvent(e); }
} // namespace Pawlygram::Clips
