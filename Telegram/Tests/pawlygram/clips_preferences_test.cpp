// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_preferences.h"

#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>

#include <QtCore/QDataStream>
#include <QtCore/QIODevice>

#include <cstdio>
#include <cstdlib>

using namespace Pawlygram::Clips;

#define CHECK(v) do { if (!(v)) { std::fprintf(stderr, "failed: %s at %d\n", #v, __LINE__); std::exit(1); } } while (0)

int main() {
	const auto gate = DecodePreviewGate(QJsonDocument::fromJson(R"({"v1Receipt":4,"v1Checked":150,"catalogAllowedV1":true,"catalogVerifiedV1":200})").object());
	CHECK(gate.fresh(200) && gate.fresh(379) && !gate.fresh(380));
	CHECK(!gate.fresh(199) && !gate.fresh(149));
	const auto stale = PreviewGate{ 1, 86401, true };
	CHECK(!stale.fresh(86401));
	CHECK(!DecodePreviewGate(QJsonObject()).fresh(200));
	CHECK(!DecodePreviewGate(QJsonDocument::fromJson(R"({"v1Receipt":"4","v1Checked":150,"catalogAllowedV1":true,"catalogVerifiedV1":200})").object()).fresh(200));
	auto reloaded = QJsonDocument::fromJson(R"({"v1Receipt":4,"v1Checked":150,"catalogAllowedV1":true,"catalogVerifiedV1":200,"revision":17,"sponsorsV1":["910"],"history":[2]})").object();
	CHECK(DecodePreviewGate(reloaded).fresh(201));
	CHECK(InvalidatePriorRunPreview(reloaded));
	CHECK(!DecodePreviewGate(reloaded).fresh(201));
	CHECK(!reloaded.contains("catalogAllowedV1") && !reloaded.contains("catalogVerifiedV1"));
	CHECK(reloaded.value("revision").toInt() == 17 && reloaded.value("v1Receipt").toInt() == 4);
	CHECK(reloaded.value("history").isArray() && reloaded.value("sponsorsV1").isArray());
	CHECK(!InvalidatePriorRunPreview(reloaded));
	const auto defaults = Preferences();
	CHECK(defaults.privateClips && !defaults.channelClips && !defaults.botClips);
	CHECK(!defaults.selectedOnly && defaults.clipsTab && !defaults.callsTab);
	CHECK(defaults.preferHD && !defaults.startMuted && defaults.videoCacheMB == 24);
	CHECK(DecodePreferences({}) == defaults);
	CHECK(DecodePreferences("[]") == defaults);
	CHECK(DecodePreferences("{}") == defaults);
	CHECK(DecodePreferences("{not json}") == defaults);
	CHECK(DecodePreferences(R"({"v":2,"mute":true})") == defaults);
	CHECK(DecodePreferences(EncodePreferences(defaults)) == defaults);
	auto p = defaults;
	p.startMuted = true;
	p.recommendations = false;
	p.shuffle = true;
	p.friendDays = 30;
	p.videoCacheMB = 0;
	p.selectedChats.insert("13", QStringLiteral("Друзья"));
	p.excludedChats.insert("562949953421357", "Outside");
	p.ignoredCommenters.insert("31", "Person");
	CHECK(DecodePreferences(EncodePreferences(p)) == p);
	const auto object = QJsonDocument::fromJson(EncodePreferences(p)).object();
	CHECK(object.value("mute").toBool());
	CHECK(!object.contains("consent"));
	const auto bad = DecodePreferences(R"({"v":1,"hd":"false","mute":1,"friendDays":100,"videoCacheMB":999,"excludedChats":{"a":"x","z":4},"selectedChats":{"a":"x","b":"ok"},"recommendations":true,"shuffle":true})");
	CHECK(bad.preferHD && !bad.startMuted && bad.friendDays == 7 && bad.videoCacheMB == 24);
	CHECK(bad.selectedChats.contains("a") && bad.selectedChats.contains("b"));
	CHECK(bad.excludedChats.size() == 1 && bad.recommendations && bad.shuffle);
	CHECK(!DecodePreferences(R"({"v":1,"shuffle":true})").recommendations);
	for (auto i = object.begin(); i != object.end(); ++i) {
		if (!i.value().isBool()) continue;
		auto edit = QJsonDocument::fromJson(EncodePreferences(defaults)).object();
		// Recommendations and shuffle are mutually exclusive.
		if (i.key() == "recommendations") edit["shuffle"] = false;
		if (i.key() == "shuffle") edit["recommendations"] = false;
		const auto flipped = !edit.value(i.key()).toBool();
		edit[i.key()] = flipped;
		const auto roundtrip = EncodePreferences(DecodePreferences(QJsonDocument(edit).toJson()));
		CHECK(QJsonDocument::fromJson(roundtrip).object().value(i.key()).toBool() == flipped);
	}
	// The production extension must never change a byte in the original Qt
	// stream, even after Telegram adds a field or when older accounts reopen.
	QByteArray upstream;
	{
		QDataStream writer(&upstream, QIODevice::WriteOnly);
		writer.setVersion(QDataStream::Qt_5_1);
		writer << qint32(2) << QByteArray("PGClips1") << quint64(12345678);
	}
	const auto old = UnpackAccountEnvelope(upstream);
	CHECK(old.telegram == upstream && old.preferences.isEmpty() && old.library.isEmpty());
	const auto a = PackAccountEnvelope({ upstream, EncodePreferences(p), "alice" });
	const auto b = PackAccountEnvelope({ upstream, EncodePreferences(defaults), "bob" });
	CHECK(a != b && a.startsWith(upstream) && b.startsWith(upstream));
	const auto opened = UnpackAccountEnvelope(a);
	CHECK(opened.telegram == upstream && opened.library == "alice");
	CHECK(DecodePreferences(opened.preferences) == p);
	CHECK(UnpackAccountEnvelope(b).library == "bob");
	CHECK(DecodePreferences(UnpackAccountEnvelope(b).preferences) == defaults);
	auto damaged = a;
	damaged[damaged.size() - 16] = char(255);
	CHECK(UnpackAccountEnvelope(damaged).library.isEmpty());
	auto reader = QDataStream(opened.telegram);
	reader.setVersion(QDataStream::Qt_5_1);
	qint32 version; QByteArray embedded; quint64 next;
	reader >> version >> embedded >> next;
	CHECK(reader.status() == QDataStream::Ok && reader.atEnd());
	CHECK(version == 2 && embedded == "PGClips1" && next == 12345678);
	std::puts("PASS: defaults, 40 switches, non-default round trip, default migration, typed data, filters and account separation.");
}
