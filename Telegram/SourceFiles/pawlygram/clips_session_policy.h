// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once
#include "pawlygram/clips_preferences.h"
#include <QtCore/QUrl>
namespace Pawlygram::Clips::Policy {
inline constexpr auto ConsentBot = quint64(9011045578);
inline constexpr auto AccessSeconds = qint64(86400);
inline constexpr auto Receipt = u"Доступ к клипам открыт · v1";
inline bool Fresh(qint64 checked, qint64 now) {
	return checked > 0 && checked <= now && now - checked < AccessSeconds;
}
inline bool ReceiptMatches(quint64 peer, quint64 explicitAuthor, bool isOutgoing,
		bool isForwarded, const QString &text) {
	return peer == ConsentBot && (!explicitAuthor || explicitAuthor == ConsentBot)
		&& !isOutgoing && !isForwarded && text.startsWith(QString(Receipt) + QChar('\n'));
}
enum class ChatKind { Person, Bot, Group, Broadcast };
inline bool AcceptShare(const Preferences &p, quint64 peer, quint64 author,
		ChatKind kind, bool isSelf, bool unavailable) {
	const auto key = QString::number(peer);
	if (!peer || isSelf || unavailable || p.excludedChats.contains(key)
		|| p.excludedChats.contains(QString::number(author))) return false;
	if (p.selectedChats.contains(key)) return true;
	if (p.selectedOnly) return false;
	switch (kind) {
	case ChatKind::Person: return p.privateClips;
	case ChatKind::Bot: return p.botClips;
	case ChatKind::Broadcast: return p.channelClips;
	case ChatKind::Group: return p.groupClips;
	}
	return false;
}
inline QString PostId(const QUrl &canonicalUrl) {
	const auto path = canonicalUrl.path().split(QChar('/'), Qt::SkipEmptyParts);
	if (path.size() < 3 || (path.at(path.size()-2) != u"video"
			&& path.at(path.size()-2) != u"photo")) return {};
	const auto &id = path.back();
	return id.toULongLong() > 0 ? id : QString();
}
} // namespace Pawlygram::Clips::Policy
