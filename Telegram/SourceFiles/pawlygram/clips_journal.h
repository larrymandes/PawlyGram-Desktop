// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once
namespace Main { class Session; }
namespace Window { class SessionController; }
namespace Pawlygram::Clips {
// No free-form message parameter. Do not log handles, post IDs, peer IDs,
// message text, URLs, credentials or filenames.
enum class JournalEvent {
	CatalogReady, CatalogDenied, CatalogFailed, CatalogPage,
	ConsentConfirmed, ConsentDenied, FriendPage, LikedPage,
	ReactionApplied, ReactionFailed, ThreadOpened,
	MediaReady, MediaFailed, PlaybackRetry,
	InterestsImported, InterestsExported, InterestsReset,
	GuestComplete, GuestUnavailable, ReviewConfirmed, ReviewUnconfirmed,
};
void NoteJournal(Main::Session &, JournalEvent, int metric = -1);
void ShowJournal(not_null<Window::SessionController*> controller);
} // namespace Pawlygram::Clips
