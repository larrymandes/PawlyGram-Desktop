// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_statistics.h"

#include <algorithm>
#include <cmath>

namespace Pawlygram::Clips {

void StatCounts::add(const HistoryEvent &event) {
	if (event.seen) {
		const auto n = std::uint64_t(std::max(event.earlierViews, 0)) + 1;
		views += n;
		if (event.photo.value_or(false)) photos += n;
		if (event.totalSlides.value_or(0) > 1) albums += n;
		skips += std::uint64_t(std::max(0, event.earlierSkips)) + (event.watched < 0);
		completions += std::uint64_t(std::max(0, event.earlierFinishes)) + (event.watched >= 3);
	}
	likes += event.liked;
	comments += event.commented;
	shares += event.shared;
	positive += event.mark > 0;
	negative += event.mark < 0;
}

LocalStatistics CalculateStats(const RankHistory &history,
		const std::vector<RankTag> &labels, double now) {
	LocalStatistics result;
	for (const auto &[id, event] : history.events) {
		result.total.add(event);
		if (event.features) {
			for (const auto &[topic, weight] : *event.features) {
				result.counts[topic].add(event);
			}
		}
	}
	result.model = Ranker(labels, {}).learn(history, now);
	result.importedDecay = std::exp2(-std::max(0., now - history.importedAt) / (42. * 86400.));
	return result;
}

} // namespace Pawlygram::Clips
