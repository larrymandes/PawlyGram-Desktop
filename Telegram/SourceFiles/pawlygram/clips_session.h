// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once
#include "pawlygram/clips_rank.h"
#include <QtCore/QList>
#include <QtCore/QString>
#include <QtCore/QUrl>
#include <functional>
#include <memory>
namespace Window { class SessionController; }
namespace Pawlygram::Clips {
void ForgetConsentAndOpenBot(not_null<Window::SessionController*> controller);
enum class FeedTab { ForYou, Friends, Liked };
struct FeedEntry {
	QString key;
	QUrl post;
	QString sender;
	QString note;
	quint64 peer = 0;
	quint64 senderPeer = 0;
	int message = 0;
	int channelPost = 0;
	bool localOnly = false;
	qint64 sentAt = 0;
};
struct FeedSnapshot {
	QList<FeedEntry> entries;
	QString status;
	bool loading = false;
	bool hasMore = false;
	bool needsConsent = false;
	bool permitted = false;
	qint64 accessUntil = 0;
	bool hasBefore = false;
	QString focusKey;
};
class FeedSession final {
public:
	explicit FeedSession(not_null<Window::SessionController*> controller);
	~FeedSession();
	void open(FeedTab tab, std::function<void(const FeedSnapshot&)> callback);
	void openShared(const QUrl &post, quint64 peer, int message, std::function<void(const FeedSnapshot&)> callback);
	void openScope(RankScope scope, std::function<void(const FeedSnapshot&)> callback);
	[[nodiscard]] bool acceptResolved(const FeedEntry &entry, const QString &actualId, const QString &musicId) const;
	void skipResolved(const FeedEntry &entry);
	void mark(const FeedEntry &entry, int value);
	void hideAuthor(const FeedEntry &entry, const QString &name);
	[[nodiscard]] QString reason(const FeedEntry &entry) const;
	[[nodiscard]] QList<QPair<int,QString>> topics(const FeedEntry &entry) const;
	void more();
	void before();
	void openRules();
	void withdraw(int channelPost);
	void report(const FeedEntry &entry);
	[[nodiscard]] std::optional<int> commentCount(const FeedEntry &entry) const;
	[[nodiscard]] bool canSave(const FeedEntry &entry) const;
	[[nodiscard]] bool liked(const FeedEntry &entry) const;
	void toggleLike(const FeedEntry &entry);
	void openComments(const FeedEntry &entry, std::function<void()> beforeOpen = {});
	void openSource(const FeedEntry &entry);
	void share(const FeedEntry &entry);
	void markViewed(const FeedEntry &entry);
	// The player reports seconds, 0-based slide index and count; call only
	// with a visible foreground frame and advancing active playback.
	void sample(const FeedEntry &entry, double timeSeconds, double durationSeconds, int slide, int slideCount, const QUrl &canonicalUrl = {}, const QString &clipAuthor = {});
	void endViewing();
private:
	struct Impl;
	std::unique_ptr<Impl> _impl;
};
} // namespace Pawlygram::Clips
