// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once
#include "pawlygram/clips_media_request.h"
#include <QtCore/QObject>
#include <QtGui/QImage>
#include <QtCore/QPointer>
#include <functional>
#include <memory>
namespace Pawlygram::Clips {
// Per-account in-memory LRU of validated byte ranges. Keys include the full
// signed URL. No serialized data, usernames, Telegram cookies or file cache.
class MediaCache final : public QObject {
public:
	using Clock = std::function<qint64()>;
	explicit MediaCache(Clock now = {}, QNetworkAccessManager *warmNetwork = nullptr);
	~MediaCache() override;
	void configure(int megabytes, bool preload);
	void setAccess(qint64 unixExpiry);
	void configurePhotos(bool small);
	[[nodiscard]] qint64 photoBytes() const;
	[[nodiscard]] QSize albumTarget(int pages) const;
	[[nodiscard]] QObject *retentionLifetime() const;
	void fetchPhoto(QObject *lifetime, QUrl url, int pages,
		bool prefetch, std::function<void(QImage,bool)> done);
	void clear();
	void cancelWarm();
	[[nodiscard]] bool permitted() const;
	[[nodiscard]] bool warmingAllowed() const;
	[[nodiscard]] qint64 byteCount() const;
	[[nodiscard]] int clipCount() const;
	[[nodiscard]] quint64 generation() const;
	[[nodiscard]] std::optional<MediaBytes> lookup(const QUrl &, ByteSpan, const QByteArray &validator);
	void insert(const QUrl &, qint64 offset, const MediaBytes &, quint64 generation);
	void fetch(QNetworkAccessManager *,QObject *lifetime,const QUrl &key,const QUrl &networkUrl,ByteSpan range,
		qint64 limit,QByteArray validator,std::function<void(MediaBytes)>);
	void warm(const QUrl &media);
	void warmGallery(const QUrl &first, int pages);
private:
	struct Impl;
	std::unique_ptr<Impl> _p;
};
} // namespace Pawlygram::Clips

