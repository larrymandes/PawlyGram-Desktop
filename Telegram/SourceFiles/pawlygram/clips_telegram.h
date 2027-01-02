// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once
#include "data/data_peer_id.h"
#include <functional>
class PeerData;
namespace Main { class Session; }
namespace MTP { class Sender; }
namespace Pawlygram::Clips {
// Never borrow an access hash from another account or trust a username alone.
void ResolvePinned(Main::Session &session, MTP::Sender &api,
	const QString &name, PeerId expected, std::function<void(PeerData*)> done);
}
