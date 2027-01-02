// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_statistics.h"

#include <cassert>
#include <cmath>

using namespace Pawlygram::Clips;
int main() {
	HistoryEvent viewed;
	viewed.seen = true; viewed.photo = true; viewed.totalSlides = 3;
	viewed.watched = 3; viewed.earlierViews = 2; viewed.earlierSkips = 1;
	viewed.earlierFinishes = 1; viewed.liked = true; viewed.commented = true; viewed.mark = 1;
	viewed.features = TopicWeights{{10, 4}, {12, 1}};
	HistoryEvent reaction;
	reaction.shared = true; reaction.mark = -1; reaction.features = TopicWeights{{12, 1}};
	RankHistory h;
	h.events.emplace(19,viewed); h.events.emplace(21,reaction); h.importedAt = 86400;
	const auto now = h.importedAt + 42 * 86400.;
	const auto stats = CalculateStats(h, {{10,"",{}, {}, 2}, {12,"",{}, {}, 2}}, now);
	assert(stats.total.views==3 && stats.total.albums==3 && stats.total.photos==3);
	assert(stats.total.skips==1 && stats.total.completions==2);
	assert(stats.total.likes==1 && stats.total.comments==1 && stats.total.shares==1);
	assert(stats.total.positive==1 && stats.total.negative==1);
	assert(stats.counts.at(10).shares==0 && stats.counts.at(12).shares==1);
	assert(std::abs(stats.importedDecay-.5)<1e-12);
	h.resetSeen();
	assert(!h.events.at(19).replayable); // preserving likes is significant
	h.events[19].liked=false; h.resetSeen();
	assert(h.events.at(19).replayable);
	const auto again=CalculateStats(h,{},now);
	assert(again.total.views==3 && again.total.completions==2 && again.total.skips==1);
}
