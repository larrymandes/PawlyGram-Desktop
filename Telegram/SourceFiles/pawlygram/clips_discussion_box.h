// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once
class HistoryItem;
namespace Data { struct MessagesSlice; }
namespace Window { class SessionController; }
namespace Pawlygram::Clips {
void WatchDiscussion(not_null<Window::SessionController*> controller, QWidget *owner,
	rpl::lifetime &lifetime, Fn<void()> denied, MsgId composerRoot = 0);
void OpenDiscussion(not_null<Window::SessionController*> controller, not_null<HistoryItem*> post);
void FilterDiscussionSlice(not_null<Window::SessionController*> controller, MsgId root,
	Data::MessagesSlice &slice);
}
