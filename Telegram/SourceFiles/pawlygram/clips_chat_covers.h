// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once
#include <memory>
class History;
class QWidget;
namespace Main { class Session; }
namespace HistoryView { class Element; class Media; }
namespace Pawlygram::Clips {
void AttachChatCovers(QWidget *visibleChat, not_null<History*> history, int top, int bottom);
void WarmChatCovers(QWidget *visibleChat, not_null<HistoryView::Element*> top);
void CancelChatCovers(Main::Session &session);
std::unique_ptr<HistoryView::Media> MakeChatCover(not_null<HistoryView::Element*> view);
} // namespace Pawlygram::Clips
