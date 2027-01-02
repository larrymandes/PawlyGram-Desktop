// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Pawlygram::Clips {

struct IndexTag {
	uint16_t id = 0;
	QString name, kind;
	std::vector<uint16_t> parents, needs;
	uint8_t tier = 0;
};
struct IndexRow {
	int32_t mid = 0;
	uint64_t tiktokId = 0, author = 0, sound = 0;
	std::vector<uint16_t> tags;
	uint16_t duration = 0;
	uint32_t created = 0;
	uint8_t popularity = 0, language = 0;
	bool photo = false;
	uint8_t flags = 0;
	uint16_t day = 0;
};
struct Snapshot {
	uint64_t revision = 0;
	int64_t source = 0;
	std::vector<IndexTag> tags;
	std::vector<IndexRow> rows;
	std::unordered_map<uint64_t, size_t> byTikTokId;
	qsizetype byteCount = 0;
	QString fileDigest;
	uint16_t latestDay = 0;
};
constexpr int kMaxSnapshotBytes = 64 + 512 * 1024 + 56 * 100000;
struct Control {
	int schema = 0;
	uint64_t revision = 0;
	int64_t source = 0;
	bool enabled = false;
	QString reason;
	int days = 0;
	QString version;
	int build = 0;
	std::optional<QString> sha256;
	std::optional<bool> mandatory;
	[[nodiscard]] bool requiresUpdate(int localBuild) const;
	[[nodiscard]] bool toleratesInterruption(double age, int localBuild) const;
	[[nodiscard]] int minimumDay(double now) const;
	[[nodiscard]] bool matches(const std::optional<Control> &caption, const QString &filename) const;
	bool operator==(const Control &) const = default;
};
struct TopicEntry {
	uint16_t id = 0;
	QString name;
	QStringList keywords;
	bool custom = false;
};
struct IndexPart {
	int bucket = 0;
	int32_t mid = 0;
	uint64_t revision = 0;
	int size = 0;
	QString digest;
	int32_t first = 0, last = 0;
	int count = 0;
	uint16_t day = 0;
	std::vector<uint16_t> topics;
	[[nodiscard]] bool matches(const Snapshot &snapshot) const;
};
struct Directory {
	uint64_t revision = 0;
	std::vector<IndexPart> parts;
	std::vector<TopicEntry> subjects;
	std::vector<int64_t> sponsors;
	std::unordered_set<int32_t> withdrawn;
};
[[nodiscard]] std::optional<Snapshot> ReadSnapshot(const QByteArray &, int64_t source, uint64_t newerThan);
[[nodiscard]] std::optional<Control> ReadControl(const QString &caption);
[[nodiscard]] std::optional<Control> ReadControlDocument(const QByteArray &, const QString &filename);
[[nodiscard]] std::optional<Directory> ReadDirectory(const QByteArray &, const Control &, int32_t messageId);
[[nodiscard]] std::optional<Snapshot> ReadPart(const QByteArray &, const IndexPart &);

} // namespace Pawlygram::Clips
