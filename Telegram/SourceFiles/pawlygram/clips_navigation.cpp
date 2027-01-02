// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_navigation.h"

#include "core/application.h"
#include "data/data_session.h"
#include "history/history_item.h"
#include "main/main_session.h"
#include "pawlygram/clips_domain.h"
#include "pawlygram/clips_section.h"
#include "window/section_memento.h"
#include "window/window_session_controller.h"

namespace Pawlygram::Clips {

bool CanOpenShared(HistoryItem *item) {
	return item
		&& IsServerMsgId(item->id)
		&& item->isRegular()
		&& !item->isEphemeral()
		&& item->allowsMediaDownloadControls()
		&& item->computeUnavailableReason().isEmpty();
}

bool OpenSharedFromChat(
		not_null<Window::SessionController*> controller,
		FullMsgId id,
		const QUrl &post) {
	// Resolve against the source account again at click time. An open popup
	// must not resurrect a message deleted or protected while it was shown.
	if (Core::App().passcodeLocked() || !CanOpenShared(controller->session().data().message(id))) {
		return false;
	}
	const auto link = CanonicalPost(post.toString());
	if (link.isEmpty()) {
		return false;
	}
	controller->showSection(MakeSection(link, id.peer.value, int(id.msg.bare)));
	return true;
}

} // namespace Pawlygram::Clips
