// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_preferences.h"

#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QtEndian>

#include <array>
#include <limits>

namespace Pawlygram::Clips {
namespace {

struct Switch {
	const char *key;
	bool Preferences::*field;
};

constexpr Switch kSwitches[] = {
	{ "popular", &Preferences::popularFirst },
	{ "relationships", &Preferences::showRelationships },
	{ "voiceComments", &Preferences::showVoiceComments },
	{ "stickerComments", &Preferences::showStickerComments },
	{ "startup", &Preferences::startupPreload },
	{ "privateClips", &Preferences::privateClips },
	{ "groups", &Preferences::groupClips },
	{ "channels", &Preferences::channelClips },
	{ "bots", &Preferences::botClips },
	{ "selectedOnly", &Preferences::selectedOnly },
	{ "chatSequence", &Preferences::chatSequence },
	{ "prepareReply", &Preferences::prepareReply },
	{ "shareNotes", &Preferences::showShareNotes },
	{ "reactToShares", &Preferences::reactToShares },
	{ "chatCovers", &Preferences::chatCovers },
	{ "friends", &Preferences::showFriends },
	{ "seen", &Preferences::includeSeen },
	{ "scrub", &Preferences::scrub },
	{ "hd", &Preferences::preferHD },
	{ "fitVideo", &Preferences::fitVideo },
	{ "doubleTap", &Preferences::doubleTap },
	{ "haptics", &Preferences::haptics },
	{ "mute", &Preferences::startMuted },
	{ "smallCache", &Preferences::smallCache },
	{ "history", &Preferences::saveHistory },
	{ "recommendations", &Preferences::recommendations },
	{ "shuffle", &Preferences::shuffle },
	{ "likes", &Preferences::showLikes },
	{ "glassComments", &Preferences::glassComments },
	{ "glassActions", &Preferences::glassActions },
	{ "glassTabs", &Preferences::glassTabs },
	{ "liftVideo", &Preferences::liftVideo },
	{ "showMusic", &Preferences::showMusic },
	{ "clipsTab", &Preferences::clipsTab },
	{ "contactsTab", &Preferences::contactsTab },
	{ "callsTab", &Preferences::callsTab },
	{ "comments", &Preferences::showComments },
	{ "counts", &Preferences::showCounts },
	{ "preload", &Preferences::preload },
	{ "speed", &Preferences::holdToSpeed },
};

QJsonObject WriteMap(const QMap<QString, QString> &map) {
	auto result = QJsonObject();
	for (auto i = map.cbegin(); i != map.cend(); ++i) {
		result.insert(i.key(), i.value());
	}
	return result;
}

QMap<QString, QString> ReadMap(const QJsonValue &value) {
	auto result = QMap<QString, QString>();
	const auto object = value.toObject();
	for (auto i = object.begin(); i != object.end(); ++i) {
		if (!i.key().isEmpty() && i.value().isString()) {
			result.insert(i.key(), i.value().toString());
		}
	}
	return result;
}

} // namespace

QByteArray PackAccountEnvelope(AccountEnvelope value) {
	using Count = quint32;
	constexpr auto kMax = std::numeric_limits<Count>::max();
	const auto prefsSize = value.preferences.size();
	const auto librarySize = value.library.size();
	if (prefsSize > kMax || librarySize > kMax) {
		return std::move(value.telegram);
	}
	const auto sizes = std::array{ qToBigEndian(Count(prefsSize)), qToBigEndian(Count(librarySize)) };
	value.telegram.append(value.preferences);
	value.telegram.append(value.library);
	value.telegram.append(reinterpret_cast<const char*>(sizes.data()), sizeof(sizes));
	value.telegram.append("PGClips1", 8);
	return std::move(value.telegram);
}

AccountEnvelope UnpackAccountEnvelope(const QByteArray &serialized) {
	constexpr auto kFooterSize = qsizetype(16);
	if (serialized.size() < kFooterSize || !serialized.endsWith("PGClips1")) {
		return { serialized, {}, {} };
	}
	const auto end = serialized.size() - kFooterSize;
	const auto sizes = serialized.constData() + end;
	const auto prefs = quint64(qFromBigEndian<quint32>(sizes));
	const auto library = quint64(qFromBigEndian<quint32>(sizes + 4));
	if (prefs + library > quint64(end)) {
		return { serialized, {}, {} };
	}
	const auto start = end - qsizetype(prefs + library);
	return {
		serialized.left(start),
		serialized.mid(start, qsizetype(prefs)),
		serialized.mid(start + qsizetype(prefs), qsizetype(library)),
	};
}

PreviewGate DecodePreviewGate(const QJsonObject &library) {
	return {
		library.value("v1Checked").toInteger(),
		library.value("catalogVerifiedV1").toInteger(),
		library.value("v1Receipt").toInt() > 0
			&& library.value("catalogAllowedV1").toBool(),
	};
}

bool InvalidatePriorRunPreview(QJsonObject &library) {
	// The receipt can survive relaunch; a manifest fetched by a previous
	// process is not proof of the current catalog's status or approval.
	const auto allowed = library.take("catalogAllowedV1");
	const auto checked = library.take("catalogVerifiedV1");
	return !allowed.isUndefined() || !checked.isUndefined();
}

bool PreviewGate::fresh(qint64 now) const {
	return allowed && access > 0 && control > 0 && access <= now
		&& control <= now && now - access < 86400 && now - control < 180;
}

QByteArray EncodePreferences(const Preferences &value) {
	auto object = QJsonObject();
	object.insert("v", 1);
	for (const auto &option : kSwitches) {
		object.insert(option.key, value.*(option.field));
	}
	object.insert("friendDays", value.friendDays);
	object.insert("videoCacheMB", value.videoCacheMB);
	object.insert("selectedChats", WriteMap(value.selectedChats));
	object.insert("excludedChats", WriteMap(value.excludedChats));
	object.insert("ignoredCommenters", WriteMap(value.ignoredCommenters));
	return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

Preferences DecodePreferences(const QByteArray &serialized) {
	auto result = Preferences();
	const auto object = QJsonDocument::fromJson(serialized).object();
	if (object.value("v").toInt() != 1) {
		return result;
	}
	for (const auto &option : kSwitches) {
		const auto v = object.value(option.key);
		if (v.isBool()) {
			result.*(option.field) = v.toBool();
		}
	}
	if (!object.contains("recommendations") && result.shuffle) {
		result.recommendations = false;
	}
	const auto days = object.value("friendDays").toInt(-1);
	switch (days) {
	case 0: case 1: case 7: case 30: case 90: result.friendDays = days; break;
	}
	const auto mb = object.value("videoCacheMB").toInt(-1);
	switch (mb) {
	case 0: case 8: case 24: case 48: result.videoCacheMB = mb; break;
	}
	result.selectedChats = ReadMap(object.value("selectedChats"));
	result.excludedChats = ReadMap(object.value("excludedChats"));
	result.ignoredCommenters = ReadMap(object.value("ignoredCommenters"));
	return result;
}

} // namespace Pawlygram::Clips
