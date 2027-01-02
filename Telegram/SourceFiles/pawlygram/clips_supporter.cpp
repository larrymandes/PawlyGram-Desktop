// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_supporter.h"

#include "data/data_peer.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"

#include <QtGui/QImage>

namespace Pawlygram::Clips {

bool HasSupporterBadge(PeerData *peer) {
	return peer && peer->isUser() && peer->session().settings().isClipSponsor(peerToUser(peer->id).bare);
}

const QImage &SupporterMark() {
	static const auto image = QImage(u":/gui/pawlygram/supporter.png"_q);
	return image;
}

} // namespace Pawlygram::Clips
