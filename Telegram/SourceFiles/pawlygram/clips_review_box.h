// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once
#include <QtCore/QUrl>
#include <functional>
class QMenu;
namespace Window { class SessionController; }
namespace Pawlygram::Clips {
[[nodiscard]] bool CanReview(not_null<Window::SessionController*> controller, quint64 peer, int message, const QUrl &opened);
void ShowReview(not_null<Window::SessionController*> controller, quint64 peer, int message, const QUrl &opened);
void AddUnlistAction(QMenu *menu, not_null<Window::SessionController*> controller, int channelPost, const QString &clipId, std::function<void()> confirmed);
} // namespace Pawlygram::Clips
