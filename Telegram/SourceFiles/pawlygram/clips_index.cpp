// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_index.h"
#include "pawlygram/clips_domain.h"

#include <QtCore/QCryptographicHash>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QTextBoundaryFinder>
#include <QtCore/QtEndian>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <utility>

namespace Pawlygram::Clips {
namespace {

QString Digest(const QByteArray &data) {
	return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}

QJsonValue Get(const QJsonObject &o, const char *key) {
	return o.value(QLatin1String(key));
}

std::optional<qint64> Number(const QJsonValue &v, qint64 minimum, qint64 maximum) {
	constexpr auto Invalid = std::numeric_limits<qint64>::min();
	if (!v.isDouble()) return {};
	const auto n = v.toInteger(Invalid);
	return n != Invalid && n >= minimum && n <= maximum ? std::optional<qint64>(n) : std::nullopt;
}

std::optional<qint64> N(const QJsonObject &o, const char *key, qint64 a, qint64 b) {
	return Number(Get(o, key), a, b);
}

bool ValidBytes(const QString &s, qsizetype limit) {
	return !s.isEmpty() && s.toUtf8().size() <= limit;
}

bool WithinGraphemes(const QString &s, int max) {
	if (s.size() <= max) return true;
	auto finder = QTextBoundaryFinder(QTextBoundaryFinder::Grapheme, s);
	int n = 0;
	while (finder.toNextBoundary() >= 0) if (++n > max) return false;
	return true;
}

bool U16List(const QJsonValue &v, int maxCount, bool unique, std::vector<uint16_t> &out) {
	if (!v.isArray() || v.toArray().size() > maxCount) return false;
	std::unordered_set<uint16_t> seen;
	for (const auto raw : v.toArray()) {
		const auto n = Number(raw, 0, UINT16_MAX);
		if (!n || (unique && !seen.insert(uint16_t(*n)).second)) return false;
		out.push_back(uint16_t(*n));
	}
	return true;
}

std::optional<Control> DecodeControl(const QJsonObject &o) {
	const auto schema = N(o, "schema", 3, 4);
	const auto source = N(o, "source", kSourceChannel, kSourceChannel);
	const auto rev = N(o, "revision", 1, INT64_MAX);
	const auto days = N(o, "days", 0, 3650);
	const auto build = N(o, "build", 0, INT32_MAX);
	const auto enabled = Get(o, "enabled"), reason = Get(o, "reason"), version = Get(o, "version");
	const auto mandatory = Get(o, "mandatory"), sha = Get(o, "sha256");
	if (!schema || !source || !rev || !days || !build || !enabled.isBool() || !reason.isString() || !version.isString()
		|| !WithinGraphemes(reason.toString(), 180) || !WithinGraphemes(version.toString(), 32)
		|| (!enabled.toBool() && reason.toString().isEmpty())
		|| (!mandatory.isNull() && !mandatory.isUndefined() && !mandatory.isBool())
		|| (!sha.isNull() && !sha.isUndefined() && !sha.isString())
		|| (*schema == 4 ? !mandatory.isBool() : sha.toString().size() != 64)) return {};
	Control c;
	c.schema = int(*schema);
	c.source = *source;
	c.revision = *rev;
	c.days = int(*days);
	c.build = int(*build);
	c.enabled = enabled.toBool();
	c.reason = reason.toString();
	c.version = version.toString();
	if (mandatory.isBool()) c.mandatory = mandatory.toBool();
	if (sha.isString()) c.sha256 = sha.toString();
	return c;
}

const QString &Marker() {
	static const auto value = QStringLiteral("PawlyGramManifest\n");
	return value;
}

} // namespace

std::optional<Snapshot> ReadSnapshot(const QByteArray &bytes, int64_t source, uint64_t minimum) {
	if (bytes.size() < 64 || bytes.size() > kMaxSnapshotBytes) return {};
	const auto p = reinterpret_cast<const uchar*>(bytes.constData());
	const auto u16 = [&](qsizetype i) { return qFromLittleEndian<quint16>(p + i); };
	const auto u32 = [&](qsizetype i) { return qFromLittleEndian<quint32>(p + i); };
	const auto u64 = [&](qsizetype i) { return qFromLittleEndian<quint64>(p + i); };
	const auto revision = u64(8);
	const auto count = u32(24), size = u32(28);
	if (!bytes.startsWith("PGC2") || u16(4) != 2 || u16(6) != 56 || source < 1 || source > 997852516352LL
		|| u64(16) != quint64(source) || revision <= minimum || revision > quint64(INT64_MAX)
		|| count < 1 || count > 100000 || size > 512 * 1024 || 64U + size + count * 56U != bytes.size()) return {};
	QCryptographicHash hash(QCryptographicHash::Sha256);
	hash.addData(QByteArrayView(bytes).first(32));
	hash.addData(QByteArrayView(bytes).sliced(64));
	if (hash.resultView() != QByteArrayView(bytes).sliced(32,32)) return {};
	const auto dict = QJsonDocument::fromJson(bytes.mid(64,size)).array();
	if (dict.isEmpty() || dict.size() > 4096) return {};
	Snapshot s;
	s.source = source;
	s.revision = revision;
	s.tags.reserve(dict.size());
	std::unordered_map<uint16_t,size_t> known;
	for (const auto entry : dict) {
		const auto o = entry.toObject();
		const auto id = N(o, "id", 1, UINT16_MAX), tier = N(o, "tier", 0, 2);
		IndexTag t;
		t.name = Get(o,"name").toString();
		t.kind = Get(o,"kind").toString();
		if (!id || !tier || !known.emplace(uint16_t(*id), s.tags.size()).second
			|| !ValidBytes(t.name,256) || !ValidBytes(t.kind,256) || !U16List(Get(o,"parents"),16,true,t.parents)
			|| !U16List(Get(o,"needs"),16,true,t.needs)) return {};
		t.id = uint16_t(*id);
		t.tier = uint8_t(*tier);
		s.tags.push_back(std::move(t));
	}
	std::unordered_map<uint16_t,int> height;
	std::unordered_set<uint16_t> visiting;
	const std::function<int(uint16_t,int)> validate = [&](uint16_t id, int depth) -> int {
		auto tag = known.find(id);
		if (depth >= 16 || tag == known.end()) return 0;
		const auto cached = height.find(id);
		if (cached != height.end()) return cached->second + depth <= 16 ? cached->second : 0;
		if (!visiting.insert(id).second) return 0;
		int h = 1;
		for (const auto *family : { &s.tags[tag->second].needs, &s.tags[tag->second].parents }) {
			for (const auto child : *family) {
				const auto childHeight = validate(child, depth + 1);
				if (!childHeight) return 0;
				h = std::max(h, childHeight + 1);
			}
		}
		visiting.erase(id);
		height.emplace(id,h);
		return h;
	};
	for (const auto &t : s.tags) if (!validate(t.id,0)) return {};
	s.rows.reserve(count);
	s.byTikTokId.reserve(count);
	quint32 last = 0;
	for (quint32 i = 0; i != count; ++i) {
		const auto at = qsizetype(64U + size + 56U*i);
		const auto mid = u32(at);
		IndexRow row;
		row.tiktokId = u64(at+4);
		row.language = p[at+51];
		row.flags = p[at+53];
		if (mid <= last || mid > INT32_MAX || row.tiktokId < 100000000000ULL
			|| !s.byTikTokId.emplace(row.tiktokId,i).second || row.language > 4 || p[at+52] > 1 || row.flags > 2) return {};
		row.mid = int32_t(mid);
		for (size_t j = 0; j < 8; ++j) {
			const auto tag = u16(at+28+2*j);
			if (!tag) continue;
			if (row.tags.size() != j || !known.contains(tag)
				|| std::find(row.tags.begin(), row.tags.end(), tag) != row.tags.end()) return {};
			row.tags.push_back(tag);
		}
		row.author = u64(at+12);
		row.sound = u64(at+20);
		row.duration = u16(at+44);
		row.created = u32(at+46);
		row.popularity = p[at+50];
		row.photo = p[at+52] != 0;
		row.day = u16(at+54);
		s.latestDay = std::max(s.latestDay, row.day);
		s.rows.push_back(std::move(row));
		last = mid;
	}
	s.byteCount = bytes.size();
	s.fileDigest = Digest(bytes);
	return s;
}

bool Control::requiresUpdate(int localBuild) const {
	return mandatory.value_or(false) && localBuild > 0 && build > localBuild;
}

bool Control::toleratesInterruption(double age, int localBuild) const {
	return enabled && !requiresUpdate(localBuild) && age >= 0 && age < 180;
}

int Control::minimumDay(double now) const {
	if (!days || !std::isfinite(now)) return 0;
	return int(std::clamp(std::trunc(now / 86400.) - days + 1., 0., double(INT32_MAX)));
}

bool Control::matches(const std::optional<Control> &caption, const QString &filename) const {
	return schema == 3 ? (caption && *this == *caption)
		: (!caption && filename.startsWith(QStringLiteral("PawlyGramManifest-")));
}

std::optional<Control> ReadControl(const QString &caption) {
	if (!caption.startsWith(Marker()) || caption.toUtf8().size() > 4096) return {};
	return DecodeControl(QJsonDocument::fromJson(caption.mid(Marker().size()).toUtf8()).object());
}

std::optional<Control> ReadControlDocument(const QByteArray &data, const QString &filename) {
	if (data.size() > 4 * 1024 * 1024) return {};
	const auto obj = QJsonDocument::fromJson(data).object();
	auto c = DecodeControl(obj);
	if (!c || c->schema != 4 || filename != QStringLiteral("PawlyGramManifest-%1-%2.json").arg(qulonglong(c->revision)).arg(Digest(data))) return {};
	QJsonObject projection;
	for (const auto key : {"schema","source","revision","enabled","reason","days","version","build","sha256","mandatory"}) {
		const auto v = Get(obj,key);
		if (!v.isNull() && !v.isUndefined()) projection.insert(QLatin1String(key),v);
	}
	if (Marker().toUtf8().size() + QJsonDocument(projection).toJson(QJsonDocument::Compact).size() > 4096) return {};
	return c;
}

std::optional<Directory> ReadDirectory(const QByteArray &data, const Control &control, int32_t messageId) {
	if (!control.enabled || data.size() > 4 * 1024 * 1024
		|| (control.schema != 4 && (!control.sha256 || Digest(data) != *control.sha256))) return {};
	const auto o = QJsonDocument::fromJson(data).object();
	const auto rev = N(o,"revision",1,INT64_MAX);
	const auto parts = Get(o,"parts"), subjects = Get(o,"subjects");
	if (!rev || uint64_t(*rev) != control.revision || !parts.isArray() || parts.toArray().size() > 12000) return {};
	Directory d;
	d.revision = control.revision;
	const auto hasSubjects = !subjects.isUndefined() && !subjects.isNull();
	if (control.schema == 3 && hasSubjects) {
		auto body = DecodeControl(o);
		if (!body || body->schema != 4 || body->source != control.source || body->enabled != control.enabled
			|| body->reason != control.reason || body->days != control.days || body->build != control.build
			|| body->version != control.version || body->mandatory != control.mandatory) return {};
	}
	if (control.schema == 4 || hasSubjects) {
		std::unordered_set<uint16_t> ids;
		if (!subjects.isArray() || subjects.toArray().isEmpty() || subjects.toArray().size() > 4096) return {};
		for (const auto entry : subjects.toArray()) {
			const auto topic = entry.toObject();
			const auto id = N(topic,"id",1,UINT16_MAX);
			const auto keywords = Get(topic,"keywords"), custom = Get(topic,"custom");
			TopicEntry t;
			t.name = Get(topic,"name").toString();
			if (!id || !ids.insert(uint16_t(*id)).second || !ValidBytes(t.name,256) || !keywords.isArray()
				|| keywords.toArray().size() > 24 || !custom.isBool()) return {};
			for (const auto item : keywords.toArray()) {
				if (!item.isString() || !ValidBytes(item.toString(),160)) return {};
				t.keywords.push_back(item.toString());
			}
			t.id = uint16_t(*id);
			t.custom = custom.toBool();
			d.subjects.push_back(std::move(t));
		}
	}
	for (const auto key : {"sponsors", "withdrawn"}) {
		const auto values = Get(o,key);
		if (values.isUndefined() || values.isNull()) continue;
		if (!values.isArray()) return {};
		const auto sponsors = key[0] == 's';
		for (const auto v : values.toArray()) {
			const auto n = Number(v, sponsors ? INT64_MIN : INT32_MIN, sponsors ? INT64_MAX : INT32_MAX);
			if (!n) return {};
			if (sponsors) d.sponsors.push_back(*n);
			else d.withdrawn.insert(int32_t(*n));
		}
	}
	int previous = INT32_MAX;
	std::unordered_set<int32_t> seen;
	for (const auto entry : parts.toArray()) {
		const auto part = entry.toObject();
		const auto mid = N(part,"mid",1,int64_t(messageId)-1);
		const auto first = N(part,"first",1,INT32_MAX), last = N(part,"last",1,INT32_MAX);
		const auto bucket = N(part,"bucket",0,INT32_MAX), count = N(part,"count",1,10000);
		const auto size = N(part,"size",64,kMaxSnapshotBytes), partRev = N(part,"revision",1,*rev);
		const auto day = N(part,"day",0,UINT16_MAX);
		IndexPart v;
		v.digest = Get(part,"digest").toString();
		if (!mid || !seen.insert(int32_t(*mid)).second || !first || !last || *last < *first || !bucket
			|| *bucket >= previous || *bucket != (*first-1)/10000 || *bucket != (*last-1)/10000 || !count || !size
			|| !partRev || !day || v.digest.size() != 64 || !U16List(Get(part,"topics"),16,false,v.topics)) return {};
		v.bucket = int(*bucket); v.mid = int32_t(*mid); v.first = int32_t(*first); v.last = int32_t(*last);
		v.count = int(*count); v.size = int(*size); v.revision = *partRev; v.day = uint16_t(*day);
		previous = v.bucket;
		d.parts.push_back(std::move(v));
	}
	return d;
}

bool IndexPart::matches(const Snapshot &s) const {
	return s.source == kSourceChannel && s.byteCount == size && s.fileDigest == digest && s.revision == revision
		&& s.rows.size() == size_t(count) && !s.rows.empty() && s.rows.front().mid == first && s.rows.back().mid == last
		&& s.latestDay == day;
}

std::optional<Snapshot> ReadPart(const QByteArray &bytes, const IndexPart &part) {
	if (bytes.size() != part.size) return {};
	auto snapshot = ReadSnapshot(bytes,kSourceChannel,0);
	if (!snapshot || !part.matches(*snapshot)) return {};
	return snapshot;
}

} // namespace Pawlygram::Clips
