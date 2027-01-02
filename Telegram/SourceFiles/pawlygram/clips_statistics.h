// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once

#include "pawlygram/clips_rank.h"

namespace Pawlygram::Clips {

struct StatCounts {
	std::uint64_t views = 0, photos = 0, albums = 0, completions = 0, skips = 0;
	std::uint64_t likes = 0, comments = 0, shares = 0, positive = 0, negative = 0;
	void add(const HistoryEvent &event);
};

struct LocalStatistics {
	StatCounts total;
	std::map<TopicId, StatCounts> counts;
	Ranker::Model model;
	double importedDecay = 0;
};

[[nodiscard]] LocalStatistics CalculateStats(const RankHistory &history,
	const std::vector<RankTag> &labels, double now);

} // namespace Pawlygram::Clips
