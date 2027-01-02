// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once
#include "pawlygram/clips_rank.h"
#include <QtCore/QList>
#include <QtCore/QPair>
#include <QtCore/QString>
#include <functional>
#include <memory>
namespace Main { class Session; }
namespace Pawlygram::Clips {

[[nodiscard]] RankHistory LoadLocalHistory(Main::Session &session);
void SaveLocalHistory(Main::Session &session,const RankHistory &history);
[[nodiscard]] bool IsCatalogSponsor(Main::Session &session,ClipId user);
[[nodiscard]] bool CatalogAllowPublicPreview(Main::Session &session);

// One account-scoped catalog reader. All network work is through the existing
// authenticated Telegram session; never reads an index from an arbitrary peer.
class CatalogSession final {
public:
	explicit CatalogSession(not_null<Main::Session*> session);
	~CatalogSession();
	void check(std::function<void(bool, QString)> done);
	void next(std::function<void(QList<QPair<int,QString>>, bool, QString)> done);
	void reset();
	void noteDisplay(ClipId id);
	void recordLike(ClipId id, bool liked);
	void recordViewing(ClipId id, const Viewing &view);
	void recordShared(ClipId id);
	void recordCommented(ClipId id);
	[[nodiscard]] TopicWeights exportInterests() const;
	void importInterests(TopicWeights weights,bool replace);
	void adjustTopic(TopicId topic,double delta);
	bool mark(ClipId id,int value);
	bool hideAuthor(ClipId id,QString name={});
	[[nodiscard]] QString reason(ClipId id) const;
	[[nodiscard]] QList<QPair<int,QString>> topics(ClipId id) const;
	void setScope(std::optional<RankScope> scope);
	[[nodiscard]] bool eligible(int mid,ClipId id,bool filterMix=true) const;
private:
	struct Impl;
	std::unique_ptr<Impl> _impl;
};
} // namespace Pawlygram::Clips
