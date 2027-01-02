// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Pawlygram::Clips {

using TopicId = std::uint16_t;
using ClipId = std::uint64_t;
using TopicWeights = std::map<TopicId, double>;

// A projection of the validated PGC2 snapshot. No network or account state.
struct RankTag {
	TopicId id = 0;
	std::string kind;
	std::vector<TopicId> parents, needs;
	std::uint8_t tier = 0;
};
struct RankRow {
	std::int32_t mid = 0;
	ClipId id = 0, author = 0, sound = 0;
	std::vector<TopicId> tags;
	std::uint32_t created = 0;
	std::uint16_t day = 0;
	std::uint8_t popularity = 0, language = 0, flags = 0;
};
struct Viewing {
	ClipId id = 0;
	double seconds = 0., duration = 0.;
	std::vector<std::pair<double, double>> intervals;
	std::set<int> slides;
	int slideCount = 0;
	std::optional<std::pair<double, double>> last;
	bool completed = false, manualReturn = false;
	void sample(ClipId id, double time, std::optional<std::pair<double, double>> progress, int slide, int count);
	[[nodiscard]] int points() const;
};
struct HistoryEvent {
	double at = 0.;
	int watched = 0, mark = 0;
	bool seen = false, replayable = false, liked = false, commented = false, shared = false;
	int earlierViews = 0, earlierFinishes = 0, earlierSkips = 0;
	std::optional<TopicWeights> features;
	std::optional<ClipId> author, sound;
	std::optional<bool> photo;
	std::optional<int> slides, totalSlides;
	std::optional<double> seconds;
	[[nodiscard]] bool excludedAsSeen() const { return seen && !replayable; }
	[[nodiscard]] double points() const;
	void saveSample(const Viewing &sample);
};
struct RankHistory {
	std::map<ClipId, HistoryEvent> events;
	std::vector<ClipId> recentDisplays;
	TopicWeights adjustments, imported;
	double importedAt = 0.;
	std::set<TopicId> hiddenTags;
	std::set<ClipId> hiddenAuthors;
	std::map<ClipId, std::string> authorNames;
	void noteDisplay(ClipId id);
	void record(ClipId id, double now, const std::function<void(HistoryEvent&)> &change);
	void resetSeen();
	void mergeTopics(const std::set<TopicId> &known);
};
struct RankPick {
	ClipId id = 0;
	int reason = 0;
	std::optional<TopicId> topic;
	double weight = 0., authorWeight = 0., soundWeight = 0.;
	bool languageMatch = false;
};
struct RankScope {
	enum class Kind { Topic, Sound };
	Kind kind = Kind::Topic;
	ClipId key = 0;
	static constexpr int GridPageSize = 15;
	static bool needsMore(int loaded, std::optional<int> lastVisible, bool loading, bool finished, bool failed);
};
class Ranker {
public:
	Ranker(std::vector<RankTag> tags, std::vector<RankRow> rows);
	[[nodiscard]] const TopicWeights *weights(ClipId id) const;
	[[nodiscard]] bool hidden(ClipId id, const RankHistory &history) const;
	[[nodiscard]] std::vector<ClipId> matching(const RankScope &scope, const RankHistory &history, const std::set<ClipId> &reserved, int minDay) const;
	[[nodiscard]] std::vector<RankPick> page(const RankHistory &history, const std::set<ClipId> &reserved, const std::vector<ClipId> &previous, std::uint8_t language, double now, std::mt19937_64 &random, bool includeSeen = false, int minDay = 0) const;
	[[nodiscard]] const RankRow *row(ClipId id) const;
	struct Model { TopicWeights longTerm, recent; std::map<ClipId, double> authors, sounds; };
	[[nodiscard]] Model learn(const RankHistory &history, double now) const;
private:
	std::map<TopicId, RankTag> _tags;
	std::vector<RankRow> _rows;
	std::map<ClipId, std::size_t> _byId;
	std::vector<TopicWeights> _features;
	std::vector<std::set<TopicId>> _related;
	TopicWeights _prevalence;
};

} // namespace Pawlygram::Clips
