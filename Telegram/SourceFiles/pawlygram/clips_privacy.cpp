// PawlyGram Desktop. See LICENSE for licensing details.
#include "clips_privacy.h"

#include <QtCore/QRegularExpression>

namespace Pawlygram::Clips::Privacy {
namespace {
constexpr auto kGroup = Peer{ Peer::Type::Channel, Group };
constexpr auto kSource = Peer{ Peer::Type::Channel, Source };
} // namespace

bool IsClipRoot(const Message &m) {
	static const auto pattern = QRegularExpression(QStringLiteral(
		R"(\Ahttps://(?:www\.)?tiktok\.com/@[A-Za-z0-9._]{1,64}/(?:video|photo)/[0-9]{12,24}/?\z)"));
	return m.kind == Message::Kind::Normal && m.id > 0 && m.chat == kGroup
		&& m.from == kSource && m.forwardedFrom == kSource && m.channelPost > 0
		&& pattern.match(m.text.trimmed()).hasMatch();
}

std::optional<Id> OwnRoot(const Message &m, BareId owner) {
	if (!owner || m.kind != Message::Kind::Normal || m.chat != kGroup
		|| m.from != Peer{ Peer::Type::User, owner }
		|| (m.replyPeer.type != Peer::Type::None && m.replyPeer != kGroup)) {
		return {};
	}
	const auto root = m.top.value_or(m.reply.value_or(0));
	return (root > 0 && root < m.id) ? std::optional(root) : std::nullopt;
}

std::optional<Roots> Candidates(BareId owner, Id offset,
		const std::vector<Message> &messages, Ids &scanned) {
	scanned.clear();
	if (!owner || offset < 0 || messages.size() > Limit) {
		return {};
	}
	auto result = Roots();
	for (const auto &m : messages) {
		if (m.id <= 0 || (offset && m.id >= offset) || !scanned.insert(m.id).second) {
			continue;
		}
		if (const auto root = OwnRoot(m, owner)) {
			result.emplace(m.id, *root);
		}
	}
	// A repeated page is a scan failure, not an empty/complete result.
	return (!messages.empty() && scanned.empty()) ? std::nullopt : std::optional(result);
}

std::optional<Page> Verify(BareId owner, Id offset, const std::vector<Message> &messages,
		const std::vector<Message> &roots) {
	auto scanned = Ids();
	const auto candidates = Candidates(owner, offset, messages, scanned);
	if (!candidates || roots.size() > Limit) {
		return {};
	}
	auto result = Page();
	auto verified = Ids(), ambiguous = Ids();
	for (const auto &root : roots) {
		if (IsClipRoot(root)) verified.insert(root.id);
		else ambiguous.insert(root.id);
	}
	for (const auto id : ambiguous) verified.erase(id);
	for (const auto &[id, root] : *candidates) {
		if (verified.contains(root)) result.targets.emplace(id, root);
		else ++result.unresolved;
	}
	result.checked = int(scanned.size());
	result.next = scanned.empty() ? 0 : *scanned.begin();
	return result;
}

Ids Revalidate(BareId pageOwner, BareId caller, const Roots &approved,
		const std::vector<Message> &fresh) {
	auto result = Ids();
	if (!pageOwner || pageOwner != caller || approved.empty()
		|| approved.size() > Limit || fresh.size() > Limit) return result;
	auto refused = Ids();
	for (const auto &m : fresh) {
		const auto root = OwnRoot(m, caller);
		const auto target = approved.find(m.id);
		if (root && target != approved.end() && target->second == *root) {
			result.insert(m.id);
		} else {
			refused.insert(m.id);
		}
	}
	for (const auto id : refused) result.erase(id);
	return result;
}

Ids ConfirmAbsent(const Ids &sent, const std::vector<Message> &fresh) {
	if (sent.empty() || sent.size() > Limit || fresh.size() > Limit
		|| *sent.begin() <= 0) return {};
	auto result = sent;
	for (const auto &m : fresh) {
		// An unrelated server result is not proof that the approved IDs vanished.
		if (!sent.contains(m.id)) return {};
		if (m.kind != Message::Kind::Empty) result.erase(m.id);
	}
	return result;
}

} // namespace Pawlygram::Clips::Privacy
