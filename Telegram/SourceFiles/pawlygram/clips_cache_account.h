// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once
#include "pawlygram/clips_cache.h"
namespace Main { class Session; }
namespace Window { class SessionController; }
namespace Pawlygram::Clips {
[[nodiscard]] MediaCache *AccountMediaCache(Main::Session &session);
void SetCacheAccess(Main::Session &session,qint64 verifiedUntil);
void ClearMediaCache(Main::Session &session);
void CancelMediaWarm(Main::Session &session);
void StartMediaWarmup(not_null<Window::SessionController*> controller);
} // namespace Pawlygram::Clips
