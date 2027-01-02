// Tests the exact production policy called by the Telegram RPC adapter, without network.
#include "pawlygram/clips_session_policy.h"
#include <cstdio>
#include <limits>
using namespace Pawlygram::Clips;
int main() {
	auto checks = 0, failed = 0;
	const auto expect = [&](bool ok) { ++checks; failed += !ok; };
	constexpr auto now = qint64(1800000000);
	for (const auto delta : {qint64(-90000),qint64(-86400),qint64(-86399),qint64(-1),qint64(0),qint64(1),qint64(3600)})
		expect(Policy::Fresh(now + delta,now) == (delta > -86400 && delta <= 0));
	expect(!Policy::Fresh(std::numeric_limits<qint64>::min(), now));
	expect(!Policy::Fresh(0,0));
	const auto text = QString(Policy::Receipt) + QStringLiteral("\nтекст");
	for (const auto peer : {quint64(0),quint64(5),Policy::ConsentBot})
	for (const auto author : {quint64(0),quint64(5),Policy::ConsentBot})
	for (bool out : {false,true}) for (bool fwd : {false,true})
		expect(Policy::ReceiptMatches(peer,author,out,fwd,text) == (peer == Policy::ConsentBot
			&& (author == 0 || author == Policy::ConsentBot) && !out && !fwd));
	for (const auto &invalid : {QString(Policy::Receipt),QStringLiteral("ok"),QStringLiteral(" ") + text,
			QString(text).replace(QStringLiteral("v1"),QStringLiteral("v2"))})
		expect(!Policy::ReceiptMatches(Policy::ConsentBot,0,false,false,invalid));
	using K = Policy::ChatKind;
	for (auto kind : {K::Person,K::Bot,K::Group,K::Broadcast})
	for (bool selected : {false,true}) for (bool only : {false,true})
	for (bool exceptPeer : {false,true}) for (bool exceptAuthor : {false,true})
	for (bool self : {false,true}) for (bool dead : {false,true}) {
		auto p = Preferences();
		p.selectedOnly = only;
		if (selected) p.selectedChats.insert(QStringLiteral("101"),QString());
		if (exceptPeer) p.excludedChats.insert(QStringLiteral("101"),QString());
		if (exceptAuthor) p.excludedChats.insert(QStringLiteral("202"),QString());
		expect(Policy::AcceptShare(p,101,202,kind,self,dead) ==
			(!exceptPeer && !exceptAuthor && !self && !dead && (selected || (!only && kind == K::Person))));
	}
	for (const auto &mode : {QStringLiteral("video"),QStringLiteral("photo")})
		expect(Policy::PostId(QUrl(QStringLiteral("https://www.tiktok.com/@a/")+mode+QStringLiteral("/154907893"))) == QStringLiteral("154907893"));
	expect(Policy::PostId(QUrl(QStringLiteral("https://vt.tiktok.com/jSgmE2a"))).isEmpty());
	expect(Policy::PostId(QUrl(QStringLiteral("https://www.tiktok.com/@x/video/0"))).isEmpty());
	std::printf("%d/%d Telegram session policy checks passed\n", checks-failed, checks);
	return failed != 0;
}
