// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once
#include "pawlygram/clips_topics.h"
#include <QtCore/QJsonArray>
#include <functional>
class QObject;
namespace Pawlygram::Clips {
using InterestWeights = std::map<uint16_t,double>;
constexpr auto kInterestFileLimit = 131072;
[[nodiscard]] QByteArray EncodeInterests(const InterestWeights &);
[[nodiscard]] std::optional<InterestWeights> DecodeInterests(const QByteArray &,const TopicRules &);
[[nodiscard]] QString RepostHandle(QString input);
[[nodiscard]] QString PublicRepostKey(const QByteArray &,const QString &handle);
struct GuestPage {
	bool more = false;
	QString cursor;
	QJsonArray items;
};
[[nodiscard]] std::optional<GuestPage> ReadGuestPage(const QByteArray &);
enum class RepostError { None, Profile, Unavailable, Incomplete, Empty };
// No credentials, web view, logged-in cookies, disk cache or Telegram session.
// Must only start after a user asks to analyze this profile. Destroy context to cancel.
void AnalyzeReposts(const QString &input, QObject *context, std::function<void(int,int,int)> progress,
	std::function<void(RepostError,RepostSummary)> done);
} // namespace Pawlygram::Clips
