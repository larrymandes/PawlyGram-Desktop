// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once

namespace Window { class SessionController; }

namespace Pawlygram::Clips {
// No Clips consent, third-party network, feed, or warmed channel cache is required.
void ShowCommentCleanup(not_null<Window::SessionController*> controller);
} // namespace Pawlygram::Clips
