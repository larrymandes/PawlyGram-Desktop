// PawlyGram Desktop. See LICENSE for licensing details.
#include "settings/sections/settings_pawlygram_clips.h"

#include "boxes/peer_list_box.h"
#include "boxes/peer_list_controllers.h"
#include "data/data_chat_participant_status.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "history/history.h"
#include "lang/lang_instance.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "pawlygram/clips_cleanup_box.h"
#include "pawlygram/clips_appearance_box.h"
#include "pawlygram/clips_journal.h"
#include "pawlygram/clips_statistics_box.h"
#include "pawlygram/clips_watch_history.h"
#include "pawlygram/clips_session.h"
#include "pawlygram/clips_cache_account.h"
#include "pawlygram/clips_interests_box.h"
#include "pawlygram/clips_section.h"
#include "settings/settings_common_session.h"
#include "ui/boxes/confirm_box.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/wrap/vertical_layout.h"
#include "window/section_memento.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"
#include "window/window_session_controller_link_info.h"

#include "styles/style_layers.h"
#include "styles/style_settings.h"

#include <QtGui/QDesktopServices>
#include <QtCore/QLocale>

namespace Settings {
namespace {

using Preferences = Pawlygram::Clips::Preferences;
using ChatMap = QMap<QString, QString>;

bool Russian() {
	const auto &lang = Lang::GetInstance();
	return lang.id().startsWith(u"ru", Qt::CaseInsensitive)
		|| lang.baseId().startsWith(u"ru", Qt::CaseInsensitive);
}

QString Text(const char16_t *en, const char16_t *ru) {
	return QString::fromUtf16(Russian() ? ru : en);
}

rpl::producer<QString> Label(const char16_t *en, const char16_t *ru) {
	return rpl::single(rpl::empty) | rpl::then(
		Lang::GetInstance().updated()
	) | rpl::map([=] { return Text(en, ru); });
}

class ChatSelection final : public ChatsListBoxController {
public:
	ChatSelection(not_null<::Main::Session*> session, ChatMap selected, bool peopleOnly)
	: ChatsListBoxController(session), _session(session)
	, _selected(std::move(selected)), _peopleOnly(peopleOnly) {
	}

	::Main::Session &session() const override {
		return *_session;
	}

	void rowClicked(not_null<PeerListRow*> row) override {
		delegate()->peerListSetRowChecked(row, !row->checked());
	}

private:
	void prepareViewHook() override {
		auto peers = std::vector<not_null<PeerData*>>();
		for (auto i = _selected.cbegin(); i != _selected.cend(); ++i) {
			bool valid = false;
			const auto id = i.key().toULongLong(&valid);
			if (valid && id) {
				peers.push_back(_session->data().peer(PeerId(id)));
			}
		}
		delegate()->peerListAddSelectedPeers(peers);
	}

	std::unique_ptr<Row> createRow(not_null<History*> history) override {
		return (!_peopleOnly || history->peer->isUser())
			? std::make_unique<Row>(history)
			: nullptr;
	}

	const not_null<::Main::Session*> _session;
	const ChatMap _selected;
	const bool _peopleOnly;
};

class ClipsSettings final : public Section<ClipsSettings> {
public:
	ClipsSettings(QWidget *parent, not_null<Window::SessionController*> owner)
	: Section(parent, owner) {
		const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);
		const auto session = &owner->session();
		const auto group = [=](const char16_t *en, const char16_t *ru) {
			Ui::AddSkip(content);
			Ui::AddSubsectionTitle(content, Label(en, ru));
		};
		const auto action = [=](const char16_t *en, const char16_t *ru, Fn<void()> run) {
			AddButtonWithIcon(content, Label(en, ru), st::settingsButtonNoIcon)
				->setClickedCallback(std::move(run));
		};
		const auto toggle = [=](bool Preferences::*field, const char16_t *en, const char16_t *ru) {
			const auto values = [=] { return session->settings().clipsPreferencesValue(); };
			const auto row = AddButtonWithIcon(content, Label(en, ru), st::settingsButtonNoIcon);
			row->toggleOn(values() | rpl::map([=](const Preferences &p) {
				return p.*field;
			}) | rpl::distinct_until_changed());
			row->toggledChanges() | rpl::on_next([=](bool value) {
				auto p = session->settings().clipsPreferences();
				if (p.*field == value) {
					return;
				}
				p.*field = value;
				if (value && field == &Preferences::shuffle) p.recommendations = false;
				if (value && field == &Preferences::recommendations) p.shuffle = false;
				session->settings().setClipsPreferences(std::move(p));
				session->saveSettingsDelayed();
			}, row->lifetime());
		};
		const auto peers = [=](ChatMap Preferences::*field, const char16_t *en, const char16_t *ru) {
			const auto row = AddButtonWithLabel(content, Label(en, ru),
				session->settings().clipsPreferencesValue() | rpl::map([=](const Preferences &p) {
					return QString::number((p.*field).size());
				}), st::settingsButtonNoIcon);
			row->setClickedCallback([=] {
				auto picker = std::make_unique<ChatSelection>(session,
					session->settings().clipsPreferences().*field, field == &Preferences::ignoredCommenters);
				owner->show(Box<PeerListBox>(std::move(picker), [=](not_null<PeerListBox*> box) {
					box->setTitle(Label(en, ru));
					box->addButton(tr::lng_settings_save(), [=] {
						auto p = session->settings().clipsPreferences();
						auto &out = p.*field;
						out.clear();
						for (const auto &peer : box->collectSelectedRows()) {
							const auto key = QString::number(peer->id.value);
							out.insert(key, peer->name());
							if (field == &Preferences::selectedChats) p.excludedChats.remove(key);
							if (field == &Preferences::excludedChats) p.selectedChats.remove(key);
						}
						session->settings().setClipsPreferences(std::move(p));
						session->saveSettings();
						box->closeBox();
					});
					box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
				}));
			});
		};
		const auto choice = [=](bool cache) {
			const auto field = cache ? &Preferences::videoCacheMB : &Preferences::friendDays;
			const auto title = [=] { return cache ? Label(u"Video cache", u"Видеокэш") : Label(u"Time period", u"За какой период"); };
			const auto caption = [=](int value) {
				if (cache) return value ? QString::number(value) + Text(u" MB", u" МБ") : Text(u"Off", u"Выкл.");
				return value ? QString::number(value) + Text(u" days", u" дн.") : Text(u"All time", u"Всё время");
			};
			const auto row = AddButtonWithLabel(content, title(), session->settings().clipsPreferencesValue()
				| rpl::map([=](const Preferences &p) { return caption(p.*field); }), st::settingsButtonNoIcon);
			row->setClickedCallback([=] {
				owner->show(Box([=](not_null<Ui::GenericBox*> box) {
					const auto values = cache ? std::vector{ 0, 8, 24, 48 } : std::vector{ 0, 1, 7, 30, 90 };
					auto options = std::vector<QString>();
					auto index = 0;
					for (auto i = 0; i != int(values.size()); ++i) {
						options.push_back(caption(values[i]));
						if (values[i] == session->settings().clipsPreferences().*field) index = i;
					}
					SingleChoiceBox(box, { .title = title(), .options = options, .initialSelection = index,
						.callback = [=](int value) {
							auto p = session->settings().clipsPreferences();
							p.*field = values.at(value);
							session->settings().setClipsPreferences(std::move(p));
							session->saveSettingsDelayed();
						},
					});
				}));
			});
		};

		group(u"Navigation", u"Навигация");
		action(u"Open Clips", u"Открыть клипы", [=] {
			owner->window().hideSettingsAndLayer();
			owner->showSection(Pawlygram::Clips::MakeSection());
		});
		toggle(&Preferences::clipsTab, u"Clips in the menu and sidebar", u"Клипы в меню и на боковой панели");
		toggle(&Preferences::contactsTab, u"Contacts in the folder sidebar", u"Контакты на панели папок");
		toggle(&Preferences::callsTab, u"Calls in the folder sidebar", u"Звонки на панели папок");

		group(u"Playback", u"Воспроизведение");
		toggle(&Preferences::startMuted, u"Start muted", u"Начинать без звука");
		toggle(&Preferences::preferHD, u"Prefer HD", u"Лучшее качество (HD)");
		toggle(&Preferences::fitVideo, u"Fit video to the window", u"Вписать видео в окно");
		toggle(&Preferences::scrub, u"Seek while paused", u"Перемотка на паузе");
		toggle(&Preferences::holdToSpeed, u"Hold for 2× playback", u"Удерживать для ускорения 2×");
		toggle(&Preferences::doubleTap, u"Double-click to like", u"Двойной щелчок для лайка");
		toggle(&Preferences::showMusic, u"Sound in the clip menu", u"Музыка в меню клипа");

		group(u"Appearance", u"Оформление");
		toggle(&Preferences::glassTabs, u"Tinted feed tabs", u"Тонированная панель вкладок");
		toggle(&Preferences::glassActions, u"Tinted action panel", u"Тонированная панель действий");
		toggle(&Preferences::glassComments, u"Tinted comments panel", u"Тонированная панель комментариев");
		toggle(&Preferences::liftVideo, u"Keep video above the controls", u"Показывать видео над панелью");

		group(u"Feed", u"Лента");
		toggle(&Preferences::recommendations, u"Personalized feed", u"Персональная лента");
		toggle(&Preferences::shuffle, u"Shuffle clips", u"Перемешивать клипы");
		toggle(&Preferences::showLikes, u"Like button and Likes tab", u"Лайки и вкладка «Нравится»");
		toggle(&Preferences::showCounts, u"Show counts", u"Показывать счётчики");
		toggle(&Preferences::saveHistory, u"Save watch history", u"Сохранять историю просмотров");

		action(u"Watch history", u"История просмотров", [=] { Pawlygram::Clips::ShowWatchHistory(owner); });
		action(u"Interests and recommendations", u"Интересы и рекомендации", [=] { Pawlygram::Clips::ShowInterests(owner); });
		action(u"Clips statistics", u"Статистика клипов", [=] { Pawlygram::Clips::ShowClipStatistics(owner); });
		action(u"Hidden creators", u"Скрытые авторы", [=] { Pawlygram::Clips::ShowHiddenClips(owner, true); });
		action(u"Hidden topics", u"Скрытые темы", [=] { Pawlygram::Clips::ShowHiddenClips(owner, false); });
		action(u"Reset watched clips", u"Сбросить просмотренные клипы", [=] { Pawlygram::Clips::ConfirmResetWatched(owner); });
		group(u"Friends", u"Друзья");
		toggle(&Preferences::showFriends, u"Show Friends tab", u"Показывать вкладку «Друзья»");
		choice(false);
		toggle(&Preferences::includeSeen, u"Include watched clips", u"Показывать просмотренные");
		toggle(&Preferences::selectedOnly, u"Selected chats only", u"Только выбранные чаты");
		toggle(&Preferences::privateClips, u"Private chats", u"Личные чаты");
		toggle(&Preferences::groupClips, u"Groups", u"Группы");
		toggle(&Preferences::channelClips, u"Channels", u"Каналы");
		toggle(&Preferences::botClips, u"Bots", u"Боты");
		peers(&Preferences::selectedChats, u"Include chats", u"Показывать из чатов");
		peers(&Preferences::excludedChats, u"Exclude chats", u"Исключить чаты");
		toggle(&Preferences::chatSequence, u"Browse other clips in the same chat", u"Листать другие клипы из этого чата");
		toggle(&Preferences::prepareReply, u"Prepare a reply when opening the chat", u"Подготовить ответ при переходе в чат");
		toggle(&Preferences::showShareNotes, u"Message text on clips", u"Текст из чата поверх клипа");
		toggle(&Preferences::reactToShares, u"React to shares in Telegram", u"Ставить реакции на сообщения в Telegram");

		group(u"Storage and downloads", u"Хранение и загрузка");
		choice(true);
		toggle(&Preferences::smallCache, u"Smaller photo cache", u"Меньше кэша фото");
		toggle(&Preferences::preload, u"Preload clips", u"Предзагрузка клипов");
		toggle(&Preferences::startupPreload, u"Preload on startup", u"Загружать при запуске");
		toggle(&Preferences::chatCovers, u"TikTok previews in chats", u"Обложки из TikTok в чатах");
		Ui::AddDividerText(content, Label(
			u"Chat previews can contact TikTok for public clip artwork. Turn them off to prevent these requests. Startup loading requires preloading and a nonzero video cache.",
			u"Для обложек приложение может запрашивать изображения клипов у TikTok. Чтобы не отправлять такие запросы, отключите обложки. Загрузка при запуске требует предзагрузки и ненулевого видеокэша."));
		action(u"Clear Clips media cache", u"Очистить кэш медиа клипов", [=] {
			const auto cache = Pawlygram::Clips::AccountMediaCache(*session);
			const auto count = cache->clipCount();
			const auto size = QLocale().formattedDataSize(cache->byteCount());
			owner->show(Ui::MakeConfirmBox({
				.text = rpl::single(Text(
					u"Cached videos: %1 (%2). Clear cached Clips media for this account? Likes, history and Telegram media are not changed.",
					u"Видео в кэше: %1 (%2). Очистить кэш медиа клипов этого аккаунта? Лайки, история и медиа Telegram не изменятся.").arg(count).arg(size)),
				.confirmed = [=] { Pawlygram::Clips::ClearMediaCache(*session); },
			}));
		});

		group(u"Comments", u"Комментарии");
		toggle(&Preferences::showComments, u"Show comments", u"Показывать комментарии");
		toggle(&Preferences::popularFirst, u"Popular comments first", u"Сначала популярные комментарии");
		toggle(&Preferences::showRelationships, u"Show relationship labels", u"Показывать отметки знакомых");
		toggle(&Preferences::showVoiceComments, u"Show voice comments", u"Показывать голосовые комментарии");
		toggle(&Preferences::showStickerComments, u"Show sticker comments", u"Показывать стикеры в комментариях");
		peers(&Preferences::ignoredCommenters, u"Hidden commenters", u"Скрытые комментаторы");
		action(u"Delete my comments", u"Удалить мои комментарии", [=] {
			Pawlygram::Clips::ShowCommentCleanup(owner);
		});

		action(u"Withdraw Clips consent…", u"Отозвать согласие на клипы…", [=] {
			owner->show(Ui::MakeConfirmBox({
				.text = Label(u"This locks Clips on this device and opens the private PawlyGram bot. To withdraw your consent on the server, send /withdraw there and confirm. Telegram chats stay available.",
					u"Клипы на этом устройстве будут заблокированы, затем откроется личный чат бота PawlyGram. Для отзыва согласия на сервере отправьте туда /withdraw и подтвердите. Чаты Telegram останутся доступны."),
				.confirmed = [=] { Pawlygram::Clips::ForgetConsentAndOpenBot(owner); },
				.confirmText = Label(u"Lock Clips and open bot", u"Заблокировать клипы и открыть бот"),
			}));
		});
		group(u"PawlyGram", u"PawlyGram");
		action(u"Clips journal", u"Журнал клипов", [=] { Pawlygram::Clips::ShowJournal(owner); });
		action(u"PawlyGram tour", u"Тур по PawlyGram", [=] { Pawlygram::Appearance::ShowWelcome(owner); });
		action(u"Application icon", u"Значок приложения", [=] { Pawlygram::Appearance::ShowIconPicker(owner); });

		action(u"Reports and feedback", u"Жалобы и предложения", [=] {
			Window::PeerByLinkInfo link;
			link.usernameOrId = u"pawlygrambot"_q;
			link.resolveType = Window::ResolveType::BotStart;
			link.startToken = u"feedback"_q;
			owner->showPeerByLink(link);
		});
		action(u"Project channel", u"Канал проекта", [=] {
			Window::PeerByLinkInfo link;
			link.usernameOrId = u"pawlygram"_q;
			owner->showPeerByLink(link);
		});
		action(u"Project website", u"Сайт проекта", [] {
			QDesktopServices::openUrl(QUrl(u"https://pawlygram.lol/"_q));
		});
		action(u"Reset Clips settings", u"Сбросить настройки клипов", [=] {
			owner->show(Ui::MakeConfirmBox({
				.text = Label(u"Restore default settings for this account? Likes, history and consent are not changed.",
					u"Восстановить настройки этого аккаунта? Лайки, история и согласие не изменятся."),
				.confirmed = [=] {
					session->settings().setClipsPreferences(Preferences());
					session->saveSettings();
				},
			}));
		});
		Ui::AddSkip(content);
		Ui::ResizeFitChild(this, content);
	}
	rpl::producer<QString> title() override {
		return PawlyGramClipsTitle(true);
	}
};

} // namespace

Type PawlyGramClipsId() {
	return ClipsSettings::Id();
}

rpl::producer<QString> PawlyGramClipsTitle(bool settings) {
	return settings ? Label(u"Clips settings", u"Настройки клипов") : Label(u"Clips", u"Клипы");
}

} // namespace Settings
