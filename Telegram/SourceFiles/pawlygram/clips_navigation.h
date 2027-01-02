// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once

#include "data/data_msg_id.h"

class QUrl;
class HistoryItem;
namespace Window { class SessionController; }

namespace Pawlygram::Clips {

[[nodiscard]] bool CanOpenShared(HistoryItem *item);
[[nodiscard]] bool OpenSharedFromChat(
	not_null<Window::SessionController*> controller,
	FullMsgId id,
	const QUrl &post);

} // namespace Pawlygram::Clips
