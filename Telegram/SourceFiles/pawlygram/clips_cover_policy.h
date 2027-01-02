// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once
#include <algorithm>
namespace Pawlygram::Clips::CoverPolicy {
inline constexpr int Concurrent = 3;
inline constexpr int PreviousMessages = 6;
inline constexpr int PreviousLinks = 2;
inline constexpr int FallbackMs = 1200;
constexpr bool Candidate(bool ordinary, bool sponsor, bool spoiler, bool protectedMedia, bool telegramHasArtwork) {
	return ordinary && !sponsor && !spoiler && !protectedMedia && !telegramHasArtwork;
}
constexpr bool Network(bool chatActive, bool access, bool sameMessageAndUrl,
		bool visible, bool nearTop, bool isDirect, bool directEnabled) {
	return chatActive && access && sameMessageAndUrl && (visible || nearTop) && (!isDirect || directEnabled);
}
template <typename Queue>
auto Next(Queue &queue) {
	const auto visible=std::find_if(queue.begin(),queue.end(),[](const auto &row){return row.visible;});
	return visible==queue.end()?queue.begin():visible;
}
template <typename Advance,typename Visit>
void LookBehind(Advance advance,Visit visit) {
	for(int i=0,links=0;i<PreviousMessages && links<PreviousLinks && advance();++i) if(visit())++links;
}
} // namespace Pawlygram::Clips::CoverPolicy
