// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QMap>
#include <QtCore/QJsonObject>
#include <QtCore/QString>

namespace Pawlygram::Clips {

// Consent is deliberately not a preference: resetting UI options can't grant it.
struct Preferences {
	bool popularFirst = true;
	bool showRelationships = true;
	bool showVoiceComments = true;
	bool showStickerComments = true;
	bool startupPreload = true;
	bool privateClips = true;
	bool groupClips = false;
	bool channelClips = false;
	bool botClips = false;
	bool selectedOnly = false;
	bool chatSequence = true;
	bool prepareReply = true;
	bool showShareNotes = true;
	bool reactToShares = true;
	bool chatCovers = true;
	bool showFriends = true;
	bool includeSeen = false;
	bool scrub = false;
	bool preferHD = true;
	bool fitVideo = false;
	bool doubleTap = true;
	bool haptics = true;
	bool startMuted = false;
	bool smallCache = false;
	bool saveHistory = true;
	bool recommendations = true;
	bool shuffle = false;
	bool showLikes = true;
	bool glassComments = true;
	bool glassActions = true;
	bool glassTabs = true;
	bool liftVideo = false;
	bool showMusic = false;
	bool clipsTab = true;
	bool contactsTab = true;
	bool callsTab = false;
	bool showComments = true;
	bool showCounts = true;
	bool preload = true;
	bool holdToSpeed = true;
	int friendDays = 7;
	int videoCacheMB = 24;
	QMap<QString, QString> selectedChats;
	QMap<QString, QString> excludedChats;
	QMap<QString, QString> ignoredCommenters;

	friend bool operator==(const Preferences &, const Preferences &) = default;
};

// Only these verified scalar values are needed when painting chat covers.
// Object lifetime is the account's, not that of the thread or process.
struct PreviewGate {
	qint64 access = 0;
	qint64 control = 0;
	bool allowed = false;
	[[nodiscard]] bool fresh(qint64 now) const;
};
[[nodiscard]] PreviewGate DecodePreviewGate(const QJsonObject &library);
[[nodiscard]] bool InvalidatePriorRunPreview(QJsonObject &library);

// All three fields live inside the existing, encrypted account settings
// file. Detach the footer before Telegram's native reader sees its input;
// upstream may append new fields to its own stream on future updates.
struct AccountEnvelope {
	QByteArray telegram;
	QByteArray preferences;
	QByteArray library;
};
[[nodiscard]] QByteArray PackAccountEnvelope(AccountEnvelope value);
[[nodiscard]] AccountEnvelope UnpackAccountEnvelope(const QByteArray &serialized);

[[nodiscard]] QByteArray EncodePreferences(const Preferences &value);
[[nodiscard]] Preferences DecodePreferences(const QByteArray &serialized);

} // namespace Pawlygram::Clips
