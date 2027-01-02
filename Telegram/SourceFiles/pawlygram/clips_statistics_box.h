// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once
namespace Window { class SessionController; }
namespace Pawlygram::Clips {
void ShowClipStatistics(not_null<Window::SessionController*> controller);
void ShowHiddenClips(not_null<Window::SessionController*> controller, bool authors);
void ConfirmResetWatched(not_null<Window::SessionController*> controller);
} // namespace Pawlygram::Clips
