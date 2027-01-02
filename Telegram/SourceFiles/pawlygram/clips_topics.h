// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once
#include "pawlygram/clips_index.h"
#include <QtCore/QJsonObject>
#include <QtCore/QUrl>
#include <map>
#include <memory>
#include <set>

namespace Pawlygram::Clips {
class TopicRules {
public:
	TopicRules();
	explicit TopicRules(const std::vector<TopicEntry> &subjects);
	static const TopicRules &Default();
	[[nodiscard]] const std::map<uint16_t,QString> &names() const;
	[[nodiscard]] std::vector<uint16_t> search(const QString &) const;
	[[nodiscard]] std::map<uint16_t,double> classify(const QJsonObject &) const;
private:
	struct Impl;
	std::shared_ptr<const Impl> _impl;
};
// Once validated and newer, a v4 directory replaces the public names/terms.
void InstallTopicRules(const std::vector<TopicEntry> &, uint64_t revision);
[[nodiscard]] TopicRules CurrentTopicRules();
struct RepostSummary {
	int matched = 0;
	void analyze(const QJsonObject &, const TopicRules &);
	[[nodiscard]] int count() const;
	[[nodiscard]] std::map<uint16_t,double> interests() const;
private:
	std::set<QString> _ids;
	std::map<uint16_t,double> _scores;
};
struct ReviewSource {
	int64_t peer = 0, author = 0;
	int32_t message = 0;
	bool forwarded = false, regularCloud = false;
};
struct ReviewCard {
	int64_t number = 0, version = 0;
	QUrl link;
	std::vector<uint16_t> topics;
	bool approved = false, batch = false;
};
[[nodiscard]] bool AuthenticReview(const ReviewSource &);
[[nodiscard]] std::vector<ReviewCard> ParseReviewCards(const ReviewSource &, const QString &, const QUrl &opened);
[[nodiscard]] bool ModerationTarget(const QString &, int64_t account);
} // namespace Pawlygram::Clips
