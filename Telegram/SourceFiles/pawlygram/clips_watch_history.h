// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once
#include <QtCore/QUrl>
namespace Main { class Session; }
namespace Window { class SessionController; }
namespace Pawlygram::Clips {
void RecordWatch(Main::Session &,const QUrl &canonical,const QString &author);
void ShowWatchHistory(not_null<Window::SessionController*> controller);
} // namespace Pawlygram::Clips
