// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_telegram.h"
#include "main/main_session.h"
#include "data/data_session.h"
#include "mtproto/sender.h"
namespace Pawlygram::Clips {
void ResolvePinned(Main::Session &session, MTP::Sender &api,
		const QString &name, PeerId expected, std::function<void(PeerData*)> done) {
	api.request(MTPcontacts_ResolveUsername(MTP_flags(0), MTP_string(name), MTP_string()
	)).done([=, &session](const MTPcontacts_ResolvedPeer &result) {
		const auto &data = result.data();
		if (peerFromMTP(data.vpeer()) != expected) {
			done(nullptr);
			return;
		}
		session.data().processUsers(data.vusers());
		session.data().processChats(data.vchats());
		done(session.data().peerLoaded(expected));
	}).fail([=] { done(nullptr); }).send();
}
} // namespace Pawlygram::Clips
