// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once

#include <QtCore/QString>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <vector>

namespace Pawlygram::Clips::Privacy {

using BareId = std::uint64_t;
using Id = std::int32_t;
using Roots = std::map<Id, Id>;
using Ids = std::set<Id>;
inline constexpr BareId Source = 5885121097ULL;
inline constexpr BareId Group = 5650704347ULL;
inline constexpr int Limit = 100;

// Telegram peer namespaces are distinct even when the numeric IDs coincide.
struct Peer {
	enum class Type { None, User, Chat, Channel } type = Type::None;
	BareId id = 0;
	friend bool operator==(const Peer &, const Peer &) = default;
};
struct Message {
	enum class Kind { Empty, Service, Normal } kind = Kind::Empty;
	Id id = 0;
	Peer chat, from, replyPeer, forwardedFrom;
	std::optional<Id> top, reply;
	Id channelPost = 0;
	QString text;
};
struct Page {
	Roots targets;
	int checked = 0;
	int unresolved = 0;
	Id next = 0; // zero only for a terminal, empty search response.
};

[[nodiscard]] bool IsClipRoot(const Message &m);
[[nodiscard]] std::optional<Id> OwnRoot(const Message &m, BareId owner);
[[nodiscard]] std::optional<Roots> Candidates(BareId owner, Id offset,
	const std::vector<Message> &messages, Ids &scanned);
// Called only after a successful root read. A null result never permits preview/deletion.
[[nodiscard]] std::optional<Page> Verify(BareId owner, Id offset,
	const std::vector<Message> &messages, const std::vector<Message> &roots);
[[nodiscard]] Ids Revalidate(BareId pageOwner, BareId caller, const Roots &approved,
	const std::vector<Message> &fresh);
// Called only after server acknowledgement, then successful full getMessages read.
[[nodiscard]] Ids ConfirmAbsent(const Ids &sent, const std::vector<Message> &fresh);

} // namespace Pawlygram::Clips::Privacy
