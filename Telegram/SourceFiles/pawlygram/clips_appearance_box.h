// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once
class QImage;
namespace Window { class SessionController; }
namespace Pawlygram::Appearance {
[[nodiscard]] int CurrentIcon();
[[nodiscard]] const QImage &ApplicationMark();
void ShowWelcome(not_null<Window::SessionController*> controller);
void ShowIconPicker(not_null<Window::SessionController*> controller);
} // namespace Pawlygram::Appearance
