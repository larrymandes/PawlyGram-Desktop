// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QSize>
#include <QtCore/QString>
#include <QtCore/QUrl>

#include <array>
#include <functional>
#include <optional>

class QObject;

namespace Pawlygram::Clips {

constexpr auto kSourceChannel = qint64(5885121097);
constexpr auto kIndexChannel = qint64(5826406322);
constexpr auto kMaxPageBytes = 8 * 1024 * 1024;

[[nodiscard]] QUrl CanonicalPost(const QString &text);
[[nodiscard]] QUrl FirstPost(const QString &text);
[[nodiscard]] QString ShareNote(const QString &text);
[[nodiscard]] bool IsMediaUrl(const QUrl &url);

struct Clip {
	QString id, handle, author, caption, musicId, musicTitle, musicArtist;
	QUrl link, media, cover, avatar, original, audio, musicCover;
	QList<QUrl> photos, motion, streams, standard;
	QSize sourceSize;
	bool verified = false;
	bool canSave = false;
	std::optional<qint64> followers, views, posted;
	std::array<std::optional<qint64>, 3> counts;

	[[nodiscard]] QUrl quality(bool high, const QList<QUrl> &excluding = {}) const;
	[[nodiscard]] QList<QUrl> audioAlternatives() const;
};

struct Page {
	QList<Clip> clips;
	QString issue;
	std::optional<int> providerCode;
	int retryAfter = 0;
};

// Parses public metadata only; never runs page scripts, stores cookies or
// picks a neighboring post when the requested item disappears.
[[nodiscard]] Page ReadPage(const QByteArray &html, const QString &requestedId);
[[nodiscard]] QList<QUrl> PreviewCovers(const QByteArray &html, const QString &id);

// Start on the UI thread after checking the active account's consent. The
// caller owns context; destroying it aborts the request and its callback.
void ResolvePost(const QUrl &url, QObject *context, std::function<void(Page)> done);

} // namespace Pawlygram::Clips
