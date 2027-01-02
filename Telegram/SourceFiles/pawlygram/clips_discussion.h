// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once

#include <QtCore/QMap>
#include <QtCore/QSet>
#include <QtCore/QString>
#include <vector>

namespace Pawlygram::Clips::Discussion {

inline constexpr quint64 GroupHelp = 162726413;
enum class Kind { Text, Voice, Sticker, Other };
struct Comment {
	int id = 0, parent = 0, hearts = 0;
	quint64 author = 0; // Typed Telegram peer ID; channels cannot impersonate users.
	QString text;
	Kind kind = Kind::Text;
	bool forwarded = false;
};
struct Options {
	bool popular = true, voice = true, stickers = true;
	quint64 self = 0;
	QSet<quint64> ignored;
};
struct Row {
	int id = 0, depth = 0, otherReplies = 0; // otherReplies > 0 is an expansion control.
	friend bool operator==(const Row &, const Row &) = default;
};
[[nodiscard]] bool OwnNotice(const QString &text, quint64 self);
[[nodiscard]] bool Visible(const Comment &comment, const Options &options);
[[nodiscard]] std::vector<Row> Rows(const QMap<int,Comment> &comments,
	const Options &options, const QSet<int> &expanded);
[[nodiscard]] bool InThread(int id, int root, int reply, int top, bool differentPeer);
enum class Relation { None, Known, Friend };
[[nodiscard]] Relation Relationship(bool enabled, bool eligiblePeer, bool existingPrivateChat,
	bool foundClip, bool actualHistory);
} // namespace Pawlygram::Clips::Discussion
