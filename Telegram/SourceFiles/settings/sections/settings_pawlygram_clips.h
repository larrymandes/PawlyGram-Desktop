// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once

#include "settings/settings_type.h"

namespace Settings {

[[nodiscard]] Type PawlyGramClipsId();
[[nodiscard]] rpl::producer<QString> PawlyGramClipsTitle(bool settings);

} // namespace Settings
