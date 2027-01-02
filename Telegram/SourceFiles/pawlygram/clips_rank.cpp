// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_rank.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <numeric>

namespace Pawlygram::Clips {
namespace {
using Index = std::size_t;

template <typename M, typename K>
auto Value(const M &map, K key) -> typename M::mapped_type {
	const auto i = map.find(key);
	return i == map.end() ? typename M::mapped_type{} : i->second;
}
double WeightSum(const TopicWeights &weights) {
	return std::accumulate(weights.begin(), weights.end(), 0., [](double sum, const auto &p) { return sum + p.second; });
}
bool Intersects(const std::set<TopicId> &hidden, const TopicWeights &weights) {
	return std::any_of(weights.begin(), weights.end(), [&](const auto &p) { return hidden.count(p.first); });
}
constexpr std::pair<TopicId, TopicId> kAliases[] = {
	{ 46, 1 },
	{ 174, 1 },
	{ 190, 1 },
	{ 96, 2 },
	{ 51, 4 },
	{ 52, 4 },
	{ 53, 4 },
	{ 75, 4 },
	{ 76, 4 },
	{ 80, 4 },
	{ 140, 4 },
	{ 141, 4 },
	{ 143, 4 },
	{ 144, 4 },
	{ 168, 4 },
	{ 171, 4 },
	{ 172, 4 },
	{ 54, 5 },
	{ 59, 5 },
	{ 60, 5 },
	{ 62, 5 },
	{ 64, 5 },
	{ 94, 5 },
	{ 95, 5 },
	{ 145, 5 },
	{ 146, 5 },
	{ 55, 108 },
	{ 56, 108 },
	{ 57, 108 },
	{ 77, 108 },
	{ 100, 108 },
	{ 173, 108 },
	{ 12, 6 },
	{ 69, 7 },
	{ 92, 7 },
	{ 126, 7 },
	{ 118, 7 },
	{ 119, 7 },
	{ 120, 7 },
	{ 123, 7 },
	{ 124, 7 },
	{ 166, 7 },
	{ 175, 7 },
	{ 184, 7 },
	{ 185, 7 },
	{ 97, 8 },
	{ 72, 9 },
	{ 81, 9 },
	{ 176, 20 },
	{ 138, 24 },
	{ 139, 24 },
	{ 154, 24 },
	{ 103, 28 },
	{ 73, 39 },
	{ 82, 39 },
	{ 132, 39 },
	{ 133, 39 },
	{ 180, 39 },
	{ 182, 39 },
	{ 183, 39 },
	{ 142, 61 },
	{ 70, 65 },
	{ 71, 65 },
	{ 83, 65 },
	{ 110, 65 },
	{ 111, 65 },
	{ 112, 65 },
	{ 113, 65 },
	{ 114, 65 },
	{ 115, 65 },
	{ 116, 65 },
	{ 117, 65 },
	{ 125, 65 },
	{ 163, 65 },
	{ 164, 65 },
	{ 165, 65 },
	{ 169, 65 },
	{ 170, 65 },
	{ 158, 87 },
	{ 159, 89 },
	{ 74, 109 },
	{ 84, 121 },
	{ 122, 121 },
	{ 68, 161 },
	{ 93, 161 },
	{ 127, 161 },
	{ 128, 161 },
	{ 129, 161 },
	{ 130, 161 },
	{ 131, 161 },
	{ 134, 161 },
	{ 135, 161 },
	{ 136, 161 },
	{ 137, 161 },
	{ 167, 161 },
	{ 186, 161 },
	{ 189, 161 },
	{ 157, 88 },
	{ 160, 148 },
	{ 162, 91 },
	{ 187, 106 },
	{ 188, 106 },
	{ 149, 161 },
};
} // namespace

void Viewing::sample(ClipId newId, double time, std::optional<std::pair<double, double>> progress, int slide, int count) {
	if (id != newId) { *this = Viewing(); id = newId; }
	const auto position = progress ? progress->first : 0.;
	const auto previous = last;
	last = { time, position };
	if (count > 0) { slides.insert(slide); slideCount = count; }
	if (!previous) {
		if (seconds == 0.) {
			if (count > 0) seconds = .25;
			else if (position >= .01 && position <= 1.) {
				seconds = std::min(position, .5);
				intervals = { {0., position} };
				duration = progress ? progress->second : 0.;
			}
		}
		return;
	}
	const auto elapsed = time - previous->first;
	if (!(elapsed > 0. && elapsed <= 1.2)) return;
	if (count > 0) { seconds += elapsed; return; }
	if (!progress || !std::isfinite(progress->second) || progress->second <= 0.) return;
	duration = progress->second;
	const auto delta = position - previous->second;
	if (!(delta > 0. && delta <= elapsed * 2.2 + .08)) return;
	seconds += elapsed;
	auto merged = std::make_pair(std::max(0., previous->second), std::max(0., position));
	std::vector<std::pair<double,double>> remaining;
	for (const auto &part : intervals) {
		if (part.first <= merged.second && merged.first <= part.second) {
			merged.first = std::min(merged.first, part.first);
			merged.second = std::max(merged.second, part.second);
		} else remaining.push_back(part);
	}
	if (remaining.size() < 128) remaining.push_back(merged);
	intervals = std::move(remaining);
}
int Viewing::points() const {
	if (slideCount > 0) {
		const auto ratio = double(slides.size()) / slideCount;
		if (seconds >= 4 && ratio >= .8) return manualReturn ? 4 : 3;
		if (seconds >= 2 && ratio >= .5) return 1;
	} else if (duration > 0.) {
		const auto ratio = std::accumulate(intervals.begin(), intervals.end(), 0., [](double sum, const auto &p) { return sum + p.second - p.first; }) / duration;
		if (ratio >= .95) return manualReturn ? 4 : 3;
		if (ratio >= .5) return 1;
		if (seconds >= 1 && ratio < .25) return -1;
	}
	return seconds < 1 ? -3 : 0;
}
double HistoryEvent::points() const {
	if (mark != 0) return mark > 0 ? 10 : -15;
	return std::clamp(watched + (liked ? 5 : 0) + (commented ? 3 : 0) + (shared ? 7 : 0), -8, 8);
}
void HistoryEvent::saveSample(const Viewing &sample) {
	if (seen && replayable) {
		++earlierViews;
		if (watched >= 3) ++earlierFinishes;
		if (watched < 0) ++earlierSkips;
		watched = sample.points();
		seconds.reset(); slides.reset();
	}
	replayable = false;
	seconds = std::max(seconds.value_or(0.), sample.seconds);
	if (sample.slideCount > 0) {
		slides = std::max(slides.value_or(0), int(sample.slides.size()));
		totalSlides = sample.slideCount;
		photo = true;
	}
}
void RankHistory::noteDisplay(ClipId id) {
	recentDisplays.erase(std::remove(recentDisplays.begin(), recentDisplays.end(), id), recentDisplays.end());
	recentDisplays.push_back(id);
	if (recentDisplays.size() > 12) recentDisplays.erase(recentDisplays.begin(), recentDisplays.end() - 12);
}
void RankHistory::record(ClipId id, double now, const std::function<void(HistoryEvent&)> &change) {
	auto &event = events[id]; change(event); event.at = now;
	if (events.size() > 12000) {
		std::vector<std::pair<double, ClipId>> order;
		for (const auto &[key, value] : events) order.emplace_back(value.at, key);
		std::sort(order.begin(), order.end());
		for (int i = 0; i != 1000; ++i) events.erase(order[i].second);
	}
}
void RankHistory::resetSeen() {
	for (auto &[id, event] : events) if (event.seen && !event.liked) event.replayable = true;
}
void RankHistory::mergeTopics(const std::set<TopicId> &known) {
	std::map<TopicId, TopicId> map;
	for (const auto &[old, target] : kAliases) if (!known.count(old) && known.count(target)) map[old] = target;
	if (map.empty()) return;
	const auto merged = [&](TopicWeights &source) {
		TopicWeights result;
		for (const auto &[key, value] : source) {
			const auto target = map.count(key) ? map.at(key) : key;
			if (std::abs(value) > std::abs(Value(result, target))) result[target] = value;
		}
		source = std::move(result);
	};
	for (const auto &[old, target] : map) {
		const auto i = imported.find(old);
		if (i == imported.end()) continue;
		const auto value = i->second; imported.erase(i);
		if (std::abs(value) > std::abs(Value(imported,target))) imported[target] = value;
	}
	if (Value(map,TopicId(103)) == 28 && hiddenTags.erase(103)) hiddenTags.insert(28);
	merged(adjustments);
	for (auto &[id,event] : events) if (event.features) merged(*event.features);
}
bool RankScope::needsMore(int loaded, std::optional<int> visible, bool loading, bool finished, bool failed) {
	return !loading && !finished && !failed && loaded > 0 && visible && *visible >= loaded - 5;
}

Ranker::Ranker(std::vector<RankTag> tags, std::vector<RankRow> rows) : _rows(std::move(rows)) {
	for (auto &tag : tags) _tags.emplace(tag.id, std::move(tag));
	std::map<TopicId, std::set<TopicId>> ancestors;
	std::set<TopicId> visiting;
	std::function<std::set<TopicId>(TopicId)> parents = [&](TopicId id) {
		if (const auto it = ancestors.find(id); it != ancestors.end()) return it->second;
		const auto it = _tags.find(id);
		if (it == _tags.end() || visiting.size() >= 16 || !visiting.insert(id).second) return std::set<TopicId>();
		std::set<TopicId> result(it->second.parents.begin(), it->second.parents.end());
		result.insert(it->second.needs.begin(), it->second.needs.end());
		const auto direct = result;
		for (const auto other : direct) { auto p = parents(other); result.insert(p.begin(), p.end()); }
		visiting.erase(id); ancestors.emplace(id,result); return result;
	};
	for (Index i = 0; i != _rows.size(); ++i) {
		const auto &r = _rows[i]; _byId[r.id] = i;
		std::set<TopicId> inherited, leaves, related;
		for (const auto tag : r.tags) { auto p = parents(tag); inherited.insert(p.begin(), p.end()); }
		for (const auto tag : r.tags) if (!inherited.count(tag)) leaves.insert(tag);
		for (const auto tag : leaves) if (auto t = _tags.find(tag); t != _tags.end()) related.insert(t->second.parents.begin(),t->second.parents.end());
		_related.push_back(std::move(related));
		leaves.insert(inherited.begin(), inherited.end());
		TopicWeights weights;
		for (const auto tag : leaves) {
			const auto t = _tags.find(tag); if (t == _tags.end()) continue;
			auto w = inherited.count(tag) ? .32 : 1.;
			if (r.flags != 2) w *= std::array<double,3>{ .25,.75,1. }[std::min<int>(2,t->second.tier)];
			if (t->second.kind == "Настроение") w *= .25;
			weights[tag] = w * (r.flags == 1 ? .24 : 1.);
		}
		const auto divisor = std::max(1.,WeightSum(weights))*double(_rows.size());
		for (const auto &[tag,w] : weights) _prevalence[tag] += w/divisor;
		_features.push_back(std::move(weights));
	}
}
const RankRow *Ranker::row(ClipId id) const { const auto it = _byId.find(id); return it == _byId.end() ? nullptr : &_rows[it->second]; }
const TopicWeights *Ranker::weights(ClipId id) const { const auto it = _byId.find(id); return it == _byId.end() ? nullptr : &_features[it->second]; }
bool Ranker::hidden(ClipId id, const RankHistory &history) const {
	if (const auto e = history.events.find(id); e != history.events.end() && e->second.mark == -1) return true;
	const auto i = _byId.find(id);
	return i != _byId.end() && (history.hiddenAuthors.count(_rows[i->second].author) || Intersects(history.hiddenTags,_features[i->second]));
}
Ranker::Model Ranker::learn(const RankHistory &history, double now) const {
	Model model;
	double mass=0.,recentMass=0.;
	for (const auto &[id,event] : history.events) {
		const auto points = event.points(); if (points == 0.) continue;
		const auto age = std::max(0.,now-event.at)/86400.;
		const auto a=std::pow(2.,-age/21.), b=std::pow(2.,-age/1.5);
		const auto r=row(id);
		const auto author=r?r->author:event.author.value_or(0), sound=event.sound.value_or(r?r->sound:0);
		if(sound) model.sounds[sound]+=std::clamp(points,-5.,5.)*std::pow(2.,-age/5.);
		if(author) model.authors[author]+=points*a;
		const auto w=weights(id); const auto f=w?w:(event.features?&*event.features:nullptr); if (!f) continue;
		const auto scale=points/std::max(1.,WeightSum(*f));
		mass+=std::max(0.,points)/7*a;recentMass+=std::max(0.,points)/7*b;
		for(const auto &[tag,weight]:*f){
			const auto t=_tags.find(tag);if(t!=_tags.end()&&t->second.kind=="Настроение"&&event.mark==0)continue;
			model.longTerm[tag]+=scale*weight*a;model.recent[tag]+=scale*weight*b;
		}
	}
	const auto adjust=[&](TopicWeights &table,double count){
		if (count <= 12) return;
		const auto blend = std::min(1., (count - 12) / 18);
		for(auto &[tag,score]:table)if(score>0){const auto observed=score/7,expected=Value(_prevalence,tag)*count;
			const auto scaled=3.2*std::log((observed+2)/(expected+2))*observed/(observed+1);score=score*(1-blend)+scaled*blend;}
	};
	adjust(model.longTerm,mass);adjust(model.recent,recentMass);
	const auto decay=std::pow(2.,-std::max(0.,now-history.importedAt)/(42*86400.));
	for(const auto &[tag,w]:history.imported)if(_tags.count(tag))model.longTerm[tag]+=w*decay;
	for(const auto &[tag,w]:history.adjustments)if(std::isfinite(w))model.longTerm[tag]+=std::clamp(w,-12.,12.);
	return model;
}
std::vector<ClipId> Ranker::matching(const RankScope &scope,const RankHistory &history,const std::set<ClipId> &reserved,int minDay) const {
	std::vector<ClipId> result;
	for(Index i=0;i!=_rows.size();++i){const auto &r=_rows[i];if(r.day<minDay||reserved.count(r.id))continue;
		if(scope.kind==RankScope::Kind::Topic){if(scope.key>65535||(!std::count(r.tags.begin(),r.tags.end(),TopicId(scope.key))&&!_features[i].count(TopicId(scope.key))))continue;}
		else if(!scope.key||r.sound!=scope.key)continue;
		if (hidden(r.id, history)) continue;
		result.push_back(r.id);
		if (result.size() == 10) break;
	}return result;
}
std::vector<RankPick> Ranker::page(const RankHistory &h,const std::set<ClipId> &reserved,const std::vector<ClipId> &previous,std::uint8_t language,double now,std::mt19937_64 &random,bool includeSeen,int minDay) const {
	const auto model=learn(h,now);TopicWeights near;
	for(const auto &[tag,w]:model.longTerm)if(auto t=_tags.find(tag);t!=_tags.end())for(const auto parent:t->second.parents)near[parent]=std::max(Value(near,parent),w);
	std::vector<std::pair<double,ClipId>> replay;
	for(const auto &[id,e]:h.events)if(e.replayable)replay.emplace_back(e.at,id);
	std::sort(replay.rbegin(),replay.rend());
	std::set<ClipId> recent(h.recentDisplays.begin(),h.recentDisplays.end());
	for(Index i=0;i<std::min<Index>(10,replay.size());++i)recent.insert(replay[i].second);
	std::array<std::vector<std::pair<double,Index>>,5> pools;
	std::uniform_real_distribution<double> unit(0.,1.);
	for(Index i=0;i!=_rows.size();++i){const auto &r=_rows[i];
		if(r.day<minDay||reserved.count(r.id)||h.hiddenAuthors.count(r.author))continue;
		if(auto e=h.events.find(r.id);e!=h.events.end()&&(e->second.liked||e->second.mark<0||(e->second.excludedAsSeen()&&!includeSeen)))continue;
		const auto &w=_features[i];if(Intersects(h.hiddenTags,w))continue;
		const auto affinity=[&](const TopicWeights &table){double hi=0,lo=0;for(const auto &[id,x]:w){const auto v=x*Value(table,id);hi=std::max(hi,v);lo=std::min(lo,v);}return std::tanh((hi+lo)/5);};
		const auto a=affinity(model.longTerm),b=affinity(model.recent);double neighbor=0.;for(auto tag:_related[i])neighbor=std::max(neighbor,Value(near,tag));
		const auto age=now-double(r.created),channelAge=std::max(0.,now/86400.-double(r.day));
		const auto arrival=std::pow(2.,-channelAge/7.),fresh=r.created?std::pow(2.,-std::max(0.,age)/2592000.):0.;
		auto bias=.12*double(r.popularity)/255.+.22*unit(random);if(recent.count(r.id))bias-=3;
		bias+=.15*arrival;if(r.language==language)bias+=.08;
		bias+=.34*std::tanh(Value(model.authors,r.author)/8)+.13*std::tanh(Value(model.sounds,r.sound)/7);
		pools[0].emplace_back(bias+a+.15*b+.07*fresh,i);
		if(b>.01)pools[1].emplace_back(bias+b+.15*a,i);
		if(neighbor>0&&a<.25)pools[2].emplace_back(bias+.4*std::tanh(neighbor/5)+std::min(0.,a),i);
		if(r.created&&age>=0&&age<=2592000)pools[3].emplace_back(bias+.3*fresh+.2*a,i);
		if(a<=.25)pools[4].emplace_back(unit(random)+.1*bias+std::min(0.,a),i);
	}
	for(auto &p:pools)std::stable_sort(p.begin(),p.end(),[](auto a,auto b){return a.first>b.first;});
	std::vector<Index> trail;const auto &origin=previous.empty()?h.recentDisplays:previous;
	for(auto i=origin.size()>9?origin.size()-9:0;i<origin.size();++i)if(auto found=_byId.find(origin[i]);found!=_byId.end())trail.push_back(found->second);
	const auto alternative=pools[0].size()>1;std::set<Index> selected;std::vector<RankPick> out;
	for(const int slot:{0,1,0,2,0,3,1,0,4,0}){
		std::map<ClipId,int> authors;std::map<TopicId,int> topics;std::set<ClipId> sounds;
		for(auto i=trail.size()>9?trail.size()-9:0;i<trail.size();++i){++authors[_rows[trail[i]].author];for(const auto &[tag,w]:_features[trail[i]])++topics[tag];}
		for(auto i=trail.size()>4?trail.size()-4:0;i<trail.size();++i)sounds.insert(_rows[trail[i]].sound);
		const auto last=trail.empty()?nullptr:&_rows[trail.back()];std::optional<Index> pick;int reason=0;
		for(const auto &[source,level]:std::array<std::pair<int,int>,7>{{{slot,0},{0,0},{4,0},{0,1},{0,2},{0,3},{0,4}}}){
			for(const auto &[score,i]:pools[source]){
				if (selected.count(i)) continue;
				const auto &r = _rows[i];
				if(out.empty()&&alternative&&!h.recentDisplays.empty()&&r.id==h.recentDisplays.back())continue;
				if(level<2&&r.author>0&&((last&&last->author==r.author)||Value(authors,r.author)>=2))continue;
				if(r.sound>0&&((level<3&&sounds.count(r.sound))||(level<4&&last&&last->sound==r.sound)))continue;
				if(level==0&&std::any_of(_features[i].begin(),_features[i].end(),[&](const auto &f){auto t=_tags.find(f.first);auto cap=(t!=_tags.end()&&(t->second.kind=="Настроение"||!t->second.needs.empty()))?2:4;return Value(topics,f.first)>=cap;}))continue;
				pick=i;reason=source;break;
			}if(pick)break;
		}if(!pick)break;
		const auto i=*pick;selected.insert(i);trail.push_back(i);const auto &r=_rows[i];
		const auto &table=reason==1?model.recent:model.longTerm;std::optional<TopicId> topic;double best=0.;
		for(const auto &[id,w]:_features[i]){const auto v=w*Value(table,id);if(!topic||v>best){topic=id;best=v;}}
		out.push_back({r.id,reason,topic,best,Value(model.authors,r.author),Value(model.sounds,r.sound),r.language==language});
	}return out;
}

} // namespace Pawlygram::Clips
