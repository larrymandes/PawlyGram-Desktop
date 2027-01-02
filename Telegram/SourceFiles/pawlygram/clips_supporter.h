// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once

class PeerData;
class QImage;

namespace Pawlygram::Clips {
[[nodiscard]] bool HasSupporterBadge(PeerData *peer);
[[nodiscard]] const QImage &SupporterMark();
} // namespace Pawlygram::Clips
