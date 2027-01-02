#include "pawlygram/clips_rank.h"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace Pawlygram::Clips;
int main() {
  Viewing v;
  for (int i=0;i<=40;i++) v.sample(100, i*.25, std::make_pair(i*.25,10.),0,0);
  assert(v.points()==3 && v.seconds>=9.9);
  Viewing skip; skip.sample(101,0.,std::make_pair(0.,10.),0,0);skip.sample(101,.25,std::make_pair(9.,10.),0,0);assert(skip.points()==-3);
  Viewing photo; for(int i=0;i<=20;i++)photo.sample(102,i*.25,std::nullopt,i/5,5);assert(photo.points()==3);
  HistoryEvent event;event.mark=-1;assert(event.points()==-15);event.mark=1;assert(event.points()==10);event.mark=0;event.liked=true;event.commented=true;event.shared=true;assert(event.points()==8);
  RankHistory h;h.record(101,1000,[](auto &e){e.seen=true;e.watched=3;});h.record(102,1001,[](auto &e){e.seen=true;e.liked=true;});h.resetSeen();assert(!h.events.at(101).excludedAsSeen()&&h.events.at(102).excludedAsSeen());
  for(ClipId i=1;i<=20;i++) { h.noteDisplay(i); }
  h.noteDisplay(15);assert(h.recentDisplays.size()==12&&h.recentDisplays.back()==15);
  h.adjustments[103]=3;h.adjustments[28]=-2;h.hiddenTags.insert(103);h.mergeTopics({28});assert(h.adjustments.at(28)==3&&h.hiddenTags.count(28)&&!h.hiddenTags.count(103));
  std::vector<RankTag> tags={{1,"Genre",{}, {},2},{2,"Topic",{1},{},2},{3,"Настроение",{}, {},2}};
  std::vector<RankRow> rows;for(int i=1;i<=40;i++)rows.push_back({i,ClipId(1000+i),ClipId(100+i%7),ClipId(200+i%9),{2,3},10000,1,100,1,0});
  Ranker rank(tags,rows);assert(rank.weights(1001)->at(1)==.32&&rank.weights(1001)->at(2)==1&&rank.weights(1001)->at(3)==.25);
  RankHistory hr;hr.record(1001,50000,[](auto&e){e.liked=true;});hr.record(1002,50000,[](auto&e){e.seen=true;e.watched=-3;});hr.record(1003,50000,[](auto&e){e.mark=-1;});hr.hiddenAuthors.insert(rows[3].author);
  auto m=rank.learn(hr,50000);assert(m.longTerm.count(2)&&m.longTerm.at(3)<0);
  std::mt19937_64 random(123);auto page=rank.page(hr,{1005},{},1,50000,random);assert(!page.empty()&&page.size()<=10);std::set<ClipId> ids;for (auto &p:page){assert(ids.insert(p.id).second);assert(p.id!=1001&&p.id!=1002&&p.id!=1003&&p.id!=1005);assert(!hr.hiddenAuthors.count(rank.row(p.id)->author));}
  hr.hiddenTags.insert(1);assert(rank.page(hr,{}, {},1,50000,random).empty());hr.hiddenTags.clear();auto matches=rank.matching({RankScope::Kind::Topic,1},hr,{},0);assert(matches.size()==10&&matches[0]==1001);assert(RankScope::needsMore(15,10,false,false,false));assert(!RankScope::needsMore(15,10,true,false,false));
  // Shared iOS CheckPawlyGramClips.sh ranking fixtures, with a reproducible
  // seeded C++ PRNG. The Swift random order is intentionally not pinned.
  const ClipId base = 7300000000000000000ULL;
  std::vector<RankTag> refTags={{1,"Theme",{}, {},2},{2,"Theme",{1},{},2},{3,"Theme",{}, {},2}};
  std::vector<RankRow> refRows;
  for(int n=1;n<=16;++n) refRows.push_back({n,base+n,ClipId((n-1)%7+1),ClipId(n),{TopicId(n%2?2:3)},1710000000,19000,53,1,2});
  Ranker ref(refTags,refRows);
  RankHistory signal;signal.record(base+1,100,[](auto&e){e.liked=true;});assert(signal.events.at(base+1).points()==5);
  signal.record(base+1,100,[](auto&e){e.liked=false;e.commented=true;});assert(signal.events.at(base+1).points()==3);
  signal.record(base+1,100,[](auto&e){e.commented=false;e.shared=true;});assert(signal.events.at(base+1).points()==7);
  signal.record(base+1,100,[](auto&e){e.mark=1;});const auto before=ref.learn(signal,100).longTerm.at(2);signal.adjustments[2]=-4;
  assert(std::abs(ref.learn(signal,100).longTerm.at(2)-before+4)<.0001);
  Viewing album;for(int n=0;n<=8;++n)album.sample(55,n*.5,std::nullopt,n/5,2);assert(album.points()==3&&album.slides.size()==2);
  Viewing still;for(int n=0;n<=4;++n)still.sample(77,n,std::nullopt,0,1);assert(still.points()==3);
  Viewing partial;for(int n=0;n<=5;++n)partial.sample(88,n,std::nullopt,0,4);assert(partial.points()==0);partial.sample(99,6,std::nullopt,0,1);assert(partial.points()==-3);
  signal.record(base+1,100,[&](auto&e){e.mark=-1;e.saveSample(album);});assert(signal.events.at(base+1).points()==-15&&signal.events.at(base+1).slides==2&&ref.hidden(base+1,signal));
  assert(ref.page(signal,{}, {},1,100,random,false,19001).empty());
  RankHistory replay;std::set<ClipId> others;
  for(const auto&r:refRows){replay.record(r.id,100,[](auto&e){e.seen=true;e.watched=3;e.seconds=12;});if(r.mid>2)others.insert(r.id);}
  replay.events[base+2].mark=-1;replay.hiddenAuthors.insert(refRows[2].author);
  assert(ref.page(replay,others,{},1,100,random).empty());replay.resetSeen();auto replayPage=ref.page(replay,others,{},1,100,random);assert(replayPage.size()==1&&replayPage[0].id==base+1);
  auto likedReplay=replay;likedReplay.events[base+1].liked=true;likedReplay.events[base+1].seen=false;assert(ref.page(likedReplay,others,{},1,100,random).empty());likedReplay.events[base+1].seen=true;likedReplay.resetSeen();assert(ref.page(likedReplay,others,{},1,100,random).empty());
  replay.events[base+1].saveSample(Viewing());assert(ref.page(replay,others,{},1,100,random).empty());assert(replay.events[base+1].earlierViews==1&&replay.events[base+1].earlierFinishes==1&&replay.events[base+1].seconds==0);
  RankHistory impressions;for(int n=0;n<24;++n){const auto picks=ref.page(impressions,{}, {},1,100,random);assert(!picks.empty());assert(impressions.recentDisplays.empty()||picks[0].id!=impressions.recentDisplays.back());impressions.noteDisplay(picks[0].id);}assert(impressions.recentDisplays.size()<=12);
  auto scopedRows=refRows;for(auto&r:scopedRows){r.tags={2};r.sound=9;}Ranker scoped(refTags,scopedRows);RankHistory scopeHistory;for(const auto&r:scopedRows)scopeHistory.record(r.id,100,[](auto&e){e.liked=true;e.seen=true;});
  for(const auto scope:{RankScope{RankScope::Kind::Topic,1},RankScope{RankScope::Kind::Topic,2},RankScope{RankScope::Kind::Sound,9}}){auto first=scoped.matching(scope,scopeHistory,{},19000);auto second=scoped.matching(scope,scopeHistory,std::set<ClipId>(first.begin(),first.end()),19000);assert(first.size()==10&&second.size()==6);first.insert(first.end(),second.begin(),second.end());for(size_t n=0;n<16;++n)assert(first[n]==scopedRows[n].id);assert(scoped.matching(scope,scopeHistory,std::set<ClipId>(first.begin(),first.end()),19000).empty());assert(scoped.matching(scope,scopeHistory,{},19001).empty());}
  scopeHistory.hiddenTags={1};assert(scoped.matching({RankScope::Kind::Topic,2},scopeHistory,{},0).empty());
  auto soundRows=refRows;for(size_t n=0;n<soundRows.size();++n){soundRows[n].author=1;soundRows[n].sound=n%2+1;}Ranker sounds(refTags,soundRows);
  RankHistory listen;listen.record(base+1,100,[](auto&e){e.liked=true;});listen.record(base+2,100,[](auto&e){e.mark=-1;});auto learned=sounds.learn(listen,100);assert(learned.sounds.at(1)>0&&learned.sounds.at(2)<0&&learned.authors.at(1)<0);
  for(unsigned seed=0;seed<256;++seed){std::mt19937_64 seeded(seed);auto page1=sounds.page({}, {}, {},1,100,seeded);assert(page1.size()==10);std::vector<ClipId> ids;std::set<ClipId> reservedIds;for(auto&p:page1){ids.push_back(p.id);reservedIds.insert(p.id);}auto page2=sounds.page({},reservedIds,ids,1,100,seeded);assert(page2.size()==6);for(auto&p:page2)ids.push_back(p.id);assert(std::set<ClipId>(ids.begin(),ids.end()).size()==16);for(size_t i=1;i<ids.size();++i)assert(sounds.row(ids[i])->sound!=sounds.row(ids[i-1])->sound);}
  std::cout << "rank/viewing/history tests passed\n";
}
