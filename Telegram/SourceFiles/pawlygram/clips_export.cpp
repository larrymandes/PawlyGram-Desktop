// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_export.h"
#include "pawlygram/clips_media_request.h"

#include <QtCore/QBuffer>
#include <QtCore/QDir>
#include <QtCore/QSaveFile>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <QtGui/QImageReader>
#include <QtNetwork/QNetworkAccessManager>

namespace Pawlygram::Clips {
namespace {
constexpr qint64 kChunk = 1024 * 1024;
constexpr qint64 kFull = 64 * kChunk;
constexpr qint64 kAlbumBudget = 512 * kChunk;
constexpr qint64 kPhotoLimit = 16 * kChunk;

class Export final : public QObject {
public:
	Export(Clip c, int slide, bool all, QString path,
			std::function<bool()> allowed, std::function<void(bool)> done)
	: clip(std::move(c)), all(all), path(std::move(path)), allowed(std::move(allowed)), done(std::move(done)) {
		QTimer::singleShot(0, this, [this, slide] { start(slide); });
	}
private:
	void finish(bool ok) {
		output.reset(); temporary.reset();
		auto callback = std::move(done);
		if (callback) callback(ok);
	}
	void start(int index) {
		if (!clip.canSave || !allowed() || path.isEmpty()) { finish(false); return; }
		if (clip.photos.isEmpty()) {
			if (all || !IsMediaUrl(clip.media)) { finish(false); return; }
			return beginVideo(clip.media);
		}
		if (all) {
			if (clip.photos.size() > 100 || !QDir(path).exists()) { finish(false); return; }
			photos = clip.photos;
			temporary = std::make_unique<QTemporaryDir>(QDir(path).filePath(QStringLiteral(".PawlyGram-XXXXXX")));
			if (!temporary->isValid()) { finish(false); return; }
		} else {
			if (index < 0 || index >= clip.photos.size()) { finish(false); return; }
			photos.push_back(clip.photos[index]);
		}
		photo();
	}
	void photo() {
		if (!allowed()) { finish(false); return; }
		if (current == photos.size()) {
			if (!all) { finish(true); return; }
			auto id = clip.id;
			for (auto ch : id) if (ch < QChar('0') || ch > QChar('9')) { id.clear(); break; }
			const auto stem = QStringLiteral("PawlyGram-") + (id.isEmpty() ? QStringLiteral("Clips") : id.left(25));
			auto dir = QDir(path);
			const auto from = QFileInfo(temporary->path()).fileName();
			for (auto suffix = 0; suffix < 999; ++suffix) {
				const auto name = suffix ? stem + QChar('-') + QString::number(suffix+1) : stem;
				if (dir.exists(name)) continue;
				if (dir.rename(from, name)) {
					temporary->setAutoRemove(false); finish(true); return;
				}
				if (!dir.exists(name)) break;
			}
			finish(false); return;
		}
		FetchMedia(&network, this, photos[current], std::nullopt, kPhotoLimit, {},
			[this](MediaBytes result) {
				if (!allowed() || result.data.isEmpty() || totalBytes + result.data.size() > kAlbumBudget) {
					finish(false); return;
				}
				totalBytes += result.data.size();
				QBuffer input(&result.data); input.open(QIODevice::ReadOnly);
				QImageReader reader(&input); reader.setAutoTransform(true);
				const auto dimensions = reader.size();
				if (dimensions.isEmpty() || qint64(dimensions.width()) * dimensions.height() > 40000000) {
					finish(false); return;
				}
				const auto bitmap = reader.read();
				if (bitmap.isNull()) { finish(false); return; }
				const auto name = all
					? QDir(temporary->path()).filePath(QStringLiteral("%1.png").arg(current + 1, 3, 10, QChar('0')))
					: path;
				auto file = QSaveFile(name);
				file.setDirectWriteFallback(false);
				if (!file.open(QIODevice::WriteOnly) || !bitmap.save(&file, "PNG") || !allowed() || !file.commit()) {
					finish(false); return;
				}
				if (all && (written += QFileInfo(name).size()) > kAlbumBudget) { finish(false); return; }
				++current; photo();
			});
	}
	void beginVideo(QUrl url) {
		if (!allowed() || tried.contains(url) || !IsMediaUrl(url)) { finish(false); return; }
		tried.push_back(url);
		output = std::make_unique<QSaveFile>(path); output->setDirectWriteFallback(false);
		if (!output->open(QIODevice::WriteOnly)) { finish(false); return; }
		video(std::move(url), 0, 0, {});
	}
	void video(QUrl url, qint64 from, qint64 expected, QByteArray tag) {
		if (!allowed()) { finish(false); return; }
		FetchMedia(&network, this, url, ByteSpan{from,kChunk}, from ? kChunk : kFull, tag,
			[this, from, expected, tag](MediaBytes result) {
				if (!allowed()) { finish(false); return; }
				const auto invalid = result.data.isEmpty() || (expected && expected != result.total)
					|| (!from && (result.data.size() < 12 || result.data.mid(4,4) != QByteArray("ftyp")));
				if (invalid) {
					const auto alt = clip.quality(true,tried);
					if (tried.size() < 2 && !tried.contains(alt) && IsMediaUrl(alt)) { beginVideo(alt); return; }
					finish(false); return;
				}
				if (output->write(result.data) != result.data.size()) { finish(false); return; }
				const auto next = from + result.data.size();
				if (!result.total || next == result.total) { finish(output->commit()); return; }
				video(result.finalUrl, next, result.total, tag.isEmpty() ? result.validator : tag);
			});
	}
	Clip clip;
	bool all;
	QString path;
	std::function<bool()> allowed;
	std::function<void(bool)> done;
	QNetworkAccessManager network;
	std::unique_ptr<QTemporaryDir> temporary;
	std::unique_ptr<QSaveFile> output;
	QList<QUrl> photos, tried;
	int current = 0;
	qint64 totalBytes = 0, written = 0;
};
} // namespace
std::unique_ptr<QObject> SaveMedia(Clip clip, int slide, bool all, QString target,
		std::function<bool()> allowed, std::function<void(bool)> done) {
	return std::make_unique<Export>(std::move(clip),slide,all,std::move(target),std::move(allowed),std::move(done));
}
} // namespace Pawlygram::Clips
