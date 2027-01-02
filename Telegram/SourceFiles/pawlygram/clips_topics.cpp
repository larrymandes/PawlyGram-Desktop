// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_topics.h"
#include "pawlygram/clips_topics_data.h"
#include "pawlygram/clips_domain.h"

#include <QtCore/QCollator>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QRegularExpression>
#include <QtCore/QTextBoundaryFinder>

#include <algorithm>
#include <cmath>
#include <mutex>
#include <numeric>

namespace Pawlygram::Clips {
namespace {
using Regex = QRegularExpression;
using Pattern = std::optional<Regex>;
QString Clean(QString text) {
	return text.normalized(QString::NormalizationForm_KC).toLower().replace(QChar(0x451),QChar(0x435))
		.remove(QChar(0x200b)).trimmed();
}
QString Prefix(const QString &s, int n) {
	if (s.size() <= n) return s;
	QTextBoundaryFinder it(QTextBoundaryFinder::Grapheme,s);
	for (int i = 0; i != n; ++i) if (it.toNextBoundary() < 0) return s;
	return s.left(it.position());
}
Pattern Compile(const QString &s, bool whole) {
	if (s.isEmpty()) return {};
	auto re = Regex((whole ? QStringLiteral("^(?:%1)$") : QStringLiteral("(?<!\\w)(?:%1)(?!\\w)")).arg(s), Regex::UseUnicodePropertiesOption);
	return re.isValid() ? std::optional<Regex>(re) : std::nullopt;
}
bool Matches(const Pattern &p, const QString &s) {
	return p && !s.isEmpty() && p->match(s).hasMatch();
}
const std::map<uint16_t,uint16_t> &Aliases() {
	static const auto result = std::map<uint16_t,uint16_t>(std::begin(TopicData::Aliases),std::end(TopicData::Aliases));
	return result;
}
struct Rule {
	uint16_t id = 0;
	QString name, kind, pairTag;
	Pattern tag, text, context, pair;
	std::vector<int> codes, parents;
	int contextCode = -2;
};
struct Patterns {
	std::vector<Rule> all;
	Pattern stop;
	Patterns() {
		QByteArray bytes;
		for (const auto *part : TopicData::Json) bytes.append(part);
		const auto root = QJsonDocument::fromJson(bytes).object();
		stop = Compile(root.value(QStringLiteral("stop")).toString(),true);
		for (const auto entry : root.value(QStringLiteral("rules")).toArray()) {
			const auto o = entry.toObject();
			Rule r;
			r.id = uint16_t(o.value(QStringLiteral("id")).toInt());
			r.name = o.value(QStringLiteral("name")).toString();
			r.kind = o.value(QStringLiteral("kind")).toString();
			r.tag = Compile(o.value(QStringLiteral("tag")).toString(),true);
			r.text = Compile(o.value(QStringLiteral("text")).toString(),false);
			const auto ctx = o.value(QStringLiteral("context")).toObject();
			r.contextCode = ctx.value(QStringLiteral("code")).toInt(-2);
			r.context = Compile(ctx.value(QStringLiteral("tag")).toString(),true);
			const auto pair = o.value(QStringLiteral("pair")).toArray();
			if (!pair.isEmpty()) {
				r.pairTag = pair.first().toString();
				r.pair = Compile(pair.last().toString(),true);
			}
			for (const auto v : o.value(QStringLiteral("codes")).toArray()) r.codes.push_back(v.toInt());
			for (const auto v : o.value(QStringLiteral("parents")).toArray()) r.parents.push_back(v.toInt());
			all.push_back(std::move(r));
		}
	}
};
const Patterns &Rules() {
	static const Patterns v;
	return v;
}
struct LiveRules {
	std::mutex mutex;
	uint64_t revision = 0;
	TopicRules rules;
};
LiveRules &Live() { static LiveRules current; return current; }
const Regex &PostShape() {
	static const Regex re(QStringLiteral(R"(\A/@[a-zA-Z0-9_.]{1,64}/(?:video|photo)/[0-9]{12,24}\z)"));
	return re;
}
std::optional<int64_t> Positive(const QString &s) {
	static const Regex re(QStringLiteral(R"(\A\+?[0-9]+\z)"));
	bool ok = false;
	const auto n = s.toLongLong(&ok);
	return ok && n > 0 && re.match(s).hasMatch() ? std::optional<int64_t>(n) : std::nullopt;
}
} // namespace

struct TopicRules::Impl {
	std::map<uint16_t,QString> names;
	std::map<uint16_t,QStringList> terms;
	std::set<uint16_t> custom;
	explicit Impl(const std::vector<TopicEntry> *subjects) {
		if (subjects) {
			for (const auto &t : *subjects) {
				names.emplace(t.id,t.name);
				terms.emplace(t.id,t.keywords);
				if (t.custom) custom.insert(t.id);
			}
		} else {
			for (const auto &r : Rules().all) if (!Aliases().contains(r.id)) names.emplace(r.id,r.name);
		}
	}
	uint16_t mapped(uint16_t id) const {
		const auto it = Aliases().find(id);
		return names.contains(id) || it == Aliases().end() ? id : it->second;
	}
};
TopicRules::TopicRules() : _impl(std::make_shared<Impl>(nullptr)) {}
TopicRules::TopicRules(const std::vector<TopicEntry> &s) : _impl(std::make_shared<Impl>(&s)) {}
const TopicRules &TopicRules::Default() { static TopicRules base; return base; }
const std::map<uint16_t,QString> &TopicRules::names() const { return _impl->names; }
void InstallTopicRules(const std::vector<TopicEntry> &s, uint64_t revision) {
	if (s.empty()) return;
	auto &owner = Live();
	std::lock_guard lock(owner.mutex);
	if (revision <= owner.revision) return;
	owner.rules = TopicRules(s);
	owner.revision = revision;
}
TopicRules CurrentTopicRules() {
	auto &owner = Live();
	std::lock_guard lock(owner.mutex);
	return owner.rules;
}

std::vector<uint16_t> TopicRules::search(const QString &query) const {
	auto q = Clean(query);
	while (q.startsWith(QLatin1Char('#'))) q.remove(0,1);
	while (q.endsWith(QLatin1Char('#'))) q.chop(1);
	std::set<uint16_t> mapped;
	const auto &patterns = Rules();
	for (const auto &r : patterns.all) {
		const auto alias = Aliases().find(r.id);
		if (alias != Aliases().end() && !q.isEmpty() && (Clean(r.name).contains(q) || q == QString::number(r.id))) mapped.insert(alias->second);
	}
	if (q.size() >= 2 && Prefix(q,100) == q && !Matches(patterns.stop,q)) {
		auto compact = q; compact.remove(QLatin1Char('_')).remove(QLatin1Char(' '));
		for (const auto &r : patterns.all) {
			if (!Matches(r.tag,q) && !Matches(r.tag,compact)) continue;
			const auto id = _impl->mapped(r.id);
			if (!_impl->custom.contains(id)) mapped.insert(id);
		}
	}
	std::vector<uint16_t> result;
	for (const auto &[id,name] : names()) {
		const auto found = _impl->terms.find(id);
		if (q.isEmpty() || mapped.contains(id) || q == QString::number(id) || Clean(name).contains(q)
			|| (found != _impl->terms.end() && std::any_of(found->second.begin(),found->second.end(),[&](const QString &term){return term.contains(q);}))) result.push_back(id);
	}
	QCollator compare;
	compare.setCaseSensitivity(Qt::CaseInsensitive);
	std::stable_sort(result.begin(),result.end(),[&](auto a,auto b){ return compare.compare(names().at(a),names().at(b)) < 0; });
	return result;
}

std::map<uint16_t,double> TopicRules::classify(const QJsonObject &o) const {
	static const Regex Hashtag(QStringLiteral(R"(#(\w+))"),Regex::UseUnicodePropertiesOption);
	static const Regex Drop(QStringLiteral(R"(https?://\S+|[#@][\w.]+|[–—-]\s*бар-2\s*💿|\b(?:твич|twitch)\s*:\s*(?:mellsher|5opka)\b)"),Regex::UseUnicodePropertiesOption);
	static const Regex NonAlnum(QStringLiteral(R"([^\p{L}\p{N}]+)"));
	const auto desc = Clean(Prefix(o.value(QStringLiteral("desc")).toString(),5000));
	std::set<QString> tags;
	const auto add = [&](const char *field,const char *label) {
		const auto array = o.value(QLatin1String(field)).toArray();
		for (qsizetype i=0;i<std::min<qsizetype>(100,array.size());++i) {
			const auto s = array[i].toObject().value(QLatin1String(label)).toString();
			if (!s.isEmpty()) tags.insert(Clean(s));
		}
	};
	add("challenges","title"); add("textExtra","hashtagName");
	auto matches = Hashtag.globalMatch(desc);
	while (matches.hasNext()) tags.insert(matches.next().captured(1));
	std::set<QString> labels;
	int added = 0;
	for (const auto &tag : tags) {
		if (Prefix(tag,100) != tag || Matches(Rules().stop,tag)) continue;
		labels.insert(tag);
		if (tag.contains(QLatin1Char('_'))) { auto compact=tag; labels.insert(compact.remove(QLatin1Char('_'))); }
		if (++added == 60) break;
	}
	auto caption = QString(desc).replace(Drop,QStringLiteral(" ")).simplified();
	if (Prefix(caption,240) != caption) {
		auto head = Prefix(caption,80).section(QStringLiteral(" — "),0,0).section(QStringLiteral(". "),0,0);
		if (Prefix(head,79) != head && head.contains(QLatin1Char(' '))) head.truncate(head.lastIndexOf(QLatin1Char(' ')));
		caption = head;
	}
	QStringList stickers;
	for (const auto sticker : o.value(QStringLiteral("stickersOnItem")).toArray()) {
		for (const auto t : sticker.toObject().value(QStringLiteral("stickerText")).toArray()) if (t.isString()) stickers.push_back(t.toString());
	}
	const auto overlay = Clean(Prefix(stickers.join(QLatin1Char(' ')),300));
	const auto code = o.value(QStringLiteral("diversificationId")).toInt(-1);
	std::map<uint16_t,double> hits;
	uint16_t fallback = 0;
	const auto words = QLatin1Char(' ') + (desc + QLatin1Char(' ') + overlay).split(NonAlnum,Qt::SkipEmptyParts).join(QLatin1Char(' ')) + QLatin1Char(' ');
	for (const auto &[id,terms] : _impl->terms) {
		if (std::any_of(terms.begin(),terms.end(),[&](const QString &k) { return tags.contains(k) || words.contains(QLatin1Char(' ') + k + QLatin1Char(' ')); })) hits[id]=1.;
	}
	for (const auto &r : Rules().all) {
		const auto id = _impl->mapped(r.id);
		if (!names().contains(id) || _impl->custom.contains(id)) continue;
		const auto has = std::any_of(labels.begin(),labels.end(),[&](const QString &tag) {
			return Matches(r.tag,tag) || (r.contextCode==code && Matches(r.context,tag)) || (tags.contains(r.pairTag) && Matches(r.pair,tag));
		});
		if (has) hits[id] = std::max(hits[id],1.);
		else if (Matches(r.text,caption) || Matches(r.text,overlay)) hits[id] = std::max(hits[id],0.8);
		else if (std::find(r.codes.begin(),r.codes.end(),code) != r.codes.end()) fallback = id;
	}
	if (hits.empty() && fallback) hits[fallback] = 0.24;
	for (auto it=Rules().all.rbegin();it!=Rules().all.rend();++it) {
		auto found=hits.find(it->id);
		if (found==hits.end()) continue;
		const auto w=found->second;
		for (const auto p : it->parents) if (names().contains(p)) hits[p] = std::max(hits[p],w*0.32);
		if (!_impl->custom.contains(it->id) && it->kind==QStringLiteral("Настроение")) hits.erase(found);
	}
	return hits;
}

void RepostSummary::analyze(const QJsonObject &o, const TopicRules &rules) {
	const auto id = o.value(QStringLiteral("id")).toString();
	bool ok=false;
	const auto n=id.toULongLong(&ok);
	if (!ok || n<100000000000ULL || !_ids.insert(id).second) return;
	const auto hits=rules.classify(o);
	if (hits.empty()) return;
	++matched;
	double sum=0.;
	for (const auto &[k,v]:hits) sum+=v;
	for (const auto &[k,v]:hits) _scores[k]+=v/std::max(1.,sum);
}
int RepostSummary::count() const { return int(_ids.size()); }
std::map<uint16_t,double> RepostSummary::interests() const {
	double peak=1.;
	for (const auto &[k,v]:_scores) peak=std::max(peak,v);
	std::map<uint16_t,double> result;
	for (const auto &[k,v]:_scores) if (v>=std::min(1.,peak*.08)) result[k]=9.*std::log1p(v)/std::log1p(peak);
	return result;
}
bool AuthenticReview(const ReviewSource &s) {
	return s.peer==9011045578LL && s.author==s.peer && !s.forwarded && s.regularCloud && s.message>0;
}
std::vector<ReviewCard> ParseReviewCards(const ReviewSource &source, const QString &text, const QUrl &opened) {
	if (!AuthenticReview(source) || text.size()>131072) return {};
	const auto lines=text.split(QLatin1Char('\n'));
	if (lines.size()<4) return {};
	const auto prefix=QStringLiteral("Заявки PawlyGram · №");
	if (!lines[0].startsWith(prefix)) {
		const auto fields=lines[0].split(QStringLiteral(" · "));
		if (fields.size()<3 || fields.size()>4 || !fields[0].startsWith(QChar(0x2116)) || fields[1]!=QStringLiteral("review")) return {};
		const auto number=Positive(fields[0].mid(1));
		const auto version=fields.size()==4 ? (fields[3].startsWith(QLatin1Char('v')) ? Positive(fields[3].mid(1)) : std::nullopt) : std::optional<int64_t>(1);
		const auto link=CanonicalPost(lines[1]);
		if (!number || !version || !PostShape().match(link.path()).hasMatch() || CanonicalPost(opened.toString())!=link) return {};
		ReviewCard c;
		c.number=*number;c.version=*version;c.link=link;
		const auto begin=QStringLiteral("Темы — ");
		for (auto it=lines.crbegin();it!=lines.crend();++it) {
			if (!it->startsWith(begin)) continue;
			for (const auto &s:it->mid(begin.size()).split(QStringLiteral(", "))) {
				bool ok=false;
				const auto n=s.split(QLatin1Char(' '),Qt::SkipEmptyParts).value(0).toUShort(&ok);
				if(ok)c.topics.push_back(n);
			}
			break;
		}
		return {std::move(c)};
	}
	if (lines.size()>53 || !Positive(lines[0].mid(prefix.size()))) return {};
	const auto first=CanonicalPost(lines[1]);
	if (first.isEmpty() || first.toString()!=lines[1]) return {};
	std::set<int64_t> numbers;
	std::set<QString> ids;
	std::vector<ReviewCard> cards;
	for (qsizetype i=3;i<lines.size();++i) {
		const auto f=lines[i].split(QLatin1Char(' '));
		if(f.size()!=3)return {};
		const auto key=f[0].split(QLatin1Char('.')),path=f[2].split(QLatin1Char('/'));
		if(key.size()!=3 || path.size()!=3 || !path[0].startsWith(QLatin1Char('@')))return {};
		auto num=Positive(key[0]),version=Positive(key[1]);
		bool ok=false;path[2].toULongLong(&ok);
		if(!num||!version||!numbers.insert(*num).second || !ok || !ids.insert(path[2]).second
			|| (key[2]!=QStringLiteral("a") && key[2]!=QStringLiteral("r"))
			|| (path[1]!=QStringLiteral("v") && path[1]!=QStringLiteral("p")))return {};
		ReviewCard c;
		c.number=*num;c.version=*version;c.approved=key[2]==QStringLiteral("a");c.batch=true;
		const auto raw=QStringLiteral("https://www.tiktok.com/%1/%2/%3").arg(path[0],
			path[1]==QStringLiteral("v")?QStringLiteral("video"):QStringLiteral("photo"),path[2]);
		c.link=CanonicalPost(raw);
		if(c.link.isEmpty()||c.link.toString()!=raw||!PostShape().match(c.link.path()).hasMatch())return {};
		if(f[1]!=QStringLiteral("-"))for(const auto &n:f[1].split(QLatin1Char(','))) {
			auto t=Positive(n);
			if(!t||*t>UINT16_MAX||c.topics.size()>=8||std::find(c.topics.begin(),c.topics.end(),*t)!=c.topics.end())return {};
			c.topics.push_back(uint16_t(*t));
		}
		cards.push_back(std::move(c));
	}
	if(cards.empty()||cards[0].link!=first||std::none_of(cards.begin(),cards.end(),[&](const auto &c){return c.link==CanonicalPost(opened.toString());}))return {};
	return cards;
}
bool ModerationTarget(const QString &body, int64_t account) {
	if(account<=0)return false;
	static const Regex Split(QStringLiteral(R"(\R)"));
	const auto line=body.split(Split,Qt::SkipEmptyParts).value(0);
	const auto begin=line.indexOf(QLatin1Char('[')),end=line.indexOf(QLatin1Char(']'),begin+1);
	if(begin<0||end<=begin||Prefix(line.left(begin),128)!=line.left(begin))return false;
	auto value=line.mid(begin+1,end-begin-1);
	static const Regex trim(QStringLiteral(R"(^[ \x60]+|[ \x60]+$)"));
	return value.remove(trim)==QString::number(account);
}
} // namespace Pawlygram::Clips
