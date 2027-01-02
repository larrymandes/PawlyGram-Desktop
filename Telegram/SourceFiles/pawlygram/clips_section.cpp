// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_section.h"

#include "pawlygram/clips_domain.h"
#include "pawlygram/clips_export.h"
#include "core/file_utilities.h"
#include "ui/boxes/confirm_box.h"
#include "pawlygram/clips_player.h"
#include "pawlygram/clips_cache_account.h"
#include "pawlygram/clips_journal.h"
#include "pawlygram/clips_grid.h"
#include "pawlygram/clips_review_box.h"
#include "pawlygram/clips_session.h"
#include "pawlygram/clips_supporter.h"
#include "data/data_session.h"
#include "data/data_peer.h"
#include "lang/lang_keys.h"
#include "core/application.h"
#include "mainwidget.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "settings/sections/settings_pawlygram_clips.h"
#include "styles/style_dialogs.h"
#include "ui/chat/chat_style.h"
#include "window/section_memento.h"
#include "window/section_widget.h"
#include "window/window_session_controller.h"

#include <QtCore/QElapsedTimer>
#include <QtCore/QDateTime>
#include <QtCore/QLocale>
#include <QtCore/QTimer>
#include <QtCore/QSignalBlocker>
#include <QtCore/QPointer>
#include <QtGui/QClipboard>
#include <QtGui/QDesktopServices>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QShortcut>
#include <QtGui/QWheelEvent>
#include <QtWidgets/QApplication>
#include <QtWidgets/QAbstractButton>
#include <QtWidgets/QAbstractSlider>
#include <QtWidgets/QBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QMenu>
#include <QtWidgets/QSlider>
#include <QtWidgets/QStackedLayout>
#include <QtWidgets/QToolButton>
#include <QtWidgets/QStyle>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace Pawlygram::Clips {
namespace {

bool WindowsHighContrast() {
#ifdef Q_OS_WIN
	HIGHCONTRASTW state = {};
	state.cbSize = sizeof(state);
	return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(state), &state, 0)
		&& (state.dwFlags & HCF_HIGHCONTRASTON);
#else
	return false;
#endif
}
QString T(const char *ru, const char *en) {
	return QString::fromUtf8(Lang::Id().startsWith(QStringLiteral("ru"), Qt::CaseInsensitive) ? ru : en);
}
QString Count(qint64 value) {
	if (value < 1000) return QString::number(value);
	const auto scale = value < 1000000 ? 1000. : 1000000.;
	return QString::number(value / scale, 'f', (value < 10 * scale) ? 1 : 0)
		+ (scale == 1000 ? QStringLiteral("K") : QStringLiteral("M"));
}
// A retained native navigation entry keeps its verified ordering/cursored
// backend, not just an index into a newly randomized recommendation feed.
// No screen callback, media decoder or network-to-provider work is retained.
struct FeedLease {
	explicit FeedLease(not_null<Window::SessionController*> value)
	: controller(base::make_weak(value.get())), backend(std::make_unique<FeedSession>(value)) {}
	base::weak_ptr<Window::SessionController> controller;
	std::unique_ptr<FeedSession> backend;
	QPointer<QWidget> view;
	std::function<void(const FeedSnapshot&)> receiver;
	FeedSnapshot last;
	quint64 sequence = 0;
};
std::shared_ptr<FeedLease> Lease(not_null<Window::SessionController*> controller,
		const std::shared_ptr<FeedLease> &saved) {
	if (saved && saved->controller.get() == controller.get() && saved->backend) return saved;
	auto result = std::make_shared<FeedLease>(controller);
	controller->lifetime().add([weak=std::weak_ptr<FeedLease>(result)] {
		if (auto state=weak.lock()) {
			state->receiver={}; state->view.clear(); state->last={}; state->backend.reset();
		}
	});
	return result;
}
struct Handoff {
	QPointer<QWidget> dock;
	QPointer<ClipPlayer> player;
	Clip clip;
	QString key;
};
struct Anchor {
	FeedTab tab = FeedTab::ForYou;
	QString key;
	qint64 at = 0;
	int slide = 0;
	QUrl shared; quint64 peer = 0; int message = 0;
	std::shared_ptr<Handoff> handoff;
	std::optional<RankScope> scope; QString scopeName;
	std::shared_ptr<FeedLease> feed; bool wasMuted=false, wasPaused=false, hadPlayback=false;
};
class Memento final : public Window::SectionMemento {
public:
	explicit Memento(Anchor saved = {}) : saved(std::move(saved)) {}
	object_ptr<Window::SectionWidget> createWidget(QWidget *parent,
		not_null<Window::SessionController*> controller,
		Window::Column column, const QRect &geometry) override;
	const Anchor saved;
};

// A child of the *account's chat surface*, not a global/topmost window.
// Reparent the existing decoder: minimize/expand must not start a second
// soundtrack or download the same part again.
class MiniDock final : public QWidget {
public:
	MiniDock(not_null<Window::SessionController*> controller,
			std::shared_ptr<Handoff> handoff, FeedEntry row,
			qint64 accessUntil, bool discussion, std::function<void()> expand)
	: QWidget(controller->content()), _state(std::move(handoff)), _session(controller)
	, _row(std::move(row)), _until(accessUntil), _discussion(discussion) {
		setObjectName(QStringLiteral("PawlygramClipMiniDock"));
		setAttribute(Qt::WA_StyledBackground);
		setAutoFillBackground(true);
		auto box = new QVBoxLayout(this);
		box->setContentsMargins(2, 2, 2, 2); box->setSpacing(1);
		_bar = new QLabel(_state->clip.author, this);
		_bar->setTextFormat(Qt::PlainText); _bar->setCursor(Qt::SizeAllCursor);
		setObjectName(QStringLiteral("PawlygramClipMiniDock"));
		const auto glass = discussion ? controller->session().settings().clipsPreferences().glassComments
			: controller->session().settings().clipsPreferences().glassActions;
		if (WindowsHighContrast()) { setPalette(QApplication::palette()); }
		else if (glass) {
			setStyleSheet(QStringLiteral("#PawlygramClipMiniDock {background:%1;border:1px solid %2;border-radius:8px;}"
				"QToolButton {background:transparent;border:0;padding:4px;} QToolButton:focus{border:1px solid %2;}")
				.arg(st::windowBgOver->c.name(),st::activeButtonBg->c.name()));
		}
		_bar->setToolTip(T("Перетащите мини-плеер", "Drag the mini player"));
		_bar->installEventFilter(this); box->addWidget(_bar);
		_state->player->setParent(this);
		box->addWidget(_state->player, 1);
		auto controls = new QHBoxLayout();
		controls->setContentsMargins(0,0,0,0);
		const auto button = [&](QString title, auto fn) {
			auto b = new QToolButton(this); b->setText(title);
			b->setToolTip(title); b->setAccessibleName(title);
			connect(b, &QToolButton::clicked, this, fn); controls->addWidget(b);
			return b;
		};
		_play = button(T("Пауза", "Pause"), [=] { _state->player->setPaused(!_state->player->paused()); });
		_sound = button(T("Звук", "Sound"), [=] { _state->player->setMuted(!_state->player->muted()); });
		_expand = button(T("Развернуть", "Expand"), [=] { expand(); });
		button(T("Закрыть", "Close"), [=] { shut(); })->setText(QStringLiteral("×"));
		_grip = new QLabel(QStringLiteral("◢"),this); _grip->setCursor(Qt::SizeFDiagCursor);
		_grip->setFocusPolicy(Qt::StrongFocus); _grip->setAccessibleName(T("Размер: стрелки вверх/вниз","Resize: up/down arrows"));
		_grip->setToolTip(_grip->accessibleName()); _grip->installEventFilter(this); controls->addWidget(_grip);
		box->addLayout(controls);
		_state->dock = this;
		_state->player->changed = [=] {
			if (_closed || !_state->player) return;
			_play->setIcon(style()->standardIcon(_state->player->paused() ? QStyle::SP_MediaPlay : QStyle::SP_MediaPause));
			_sound->setIcon(style()->standardIcon(_state->player->muted() ? QStyle::SP_MediaVolumeMuted : QStyle::SP_MediaVolume));
		};
		_play->setToolButtonStyle(Qt::ToolButtonIconOnly); _sound->setToolButtonStyle(Qt::ToolButtonIconOnly);
		_state->player->changed();
		parentWidget()->installEventFilter(this);
		reposition();
		auto weak = QPointer<MiniDock>(this);
		controller->lifetime().add([weak] { if (weak) weak->shut(); });
		Core::App().passcodeLockValue() | rpl::on_next([=](bool locked) { if (locked) shut(); }, _lifetime);
		connect(&_tick, &QTimer::timeout, this, [=] {
			if (_until <= QDateTime::currentSecsSinceEpoch()) { shut(); return; }
			if (_state->player && _state->player->activelyViewing()) {
				_session.sample(_row, _state->player->position()/1000.,
					_state->player->duration()/1000., _state->player->slideIndex(), _state->player->slideCount(),_state->clip.link,_state->clip.author);
			} else _session.endViewing();
		});
		_tick.start(450);
		_session.openShared(_row.post, _row.peer, _row.message, [=](const FeedSnapshot &snapshot) {
			if (snapshot.permitted || !snapshot.loading) SetCacheAccess(controller->session(),snapshot.permitted ? snapshot.accessUntil : 0);
			if (_closed) return;
			if (snapshot.needsConsent || (!snapshot.permitted && !snapshot.loading)) { shut(); return; }
			if (snapshot.permitted && snapshot.accessUntil) _until = snapshot.accessUntil;
		});
		if (!_closed) { show(); _state->player->show(); raise(); }
	}
	~MiniDock() override {
		if (_state->player && _state->player->parentWidget() == this) _state->player->changed = {};
	}
	void shut() {
		if (std::exchange(_closed, true)) return;
		_tick.stop(); _session.endViewing();
		if (_state->player && _state->player->parentWidget() == this) {
			_state->player->changed = {};
			_state->player->clear();
		}
		hide(); deleteLater();
	}
private:
	bool eventFilter(QObject *watched, QEvent *event) override {
		if (watched == parentWidget() && event->type() == QEvent::Resize) reposition();
		if (watched == _grip) {
			if (event->type()==QEvent::MouseButtonPress) {
				auto e=static_cast<QMouseEvent*>(event);
				if(e->button()==Qt::LeftButton) { _sizing=e->globalPosition().toPoint(); _initial=size(); return true; }
			} else if (event->type()==QEvent::MouseMove && _sizing) {
				const auto d=static_cast<QMouseEvent*>(event)->globalPosition().toPoint()-*_sizing;
				_desired=_initial+QSize(d.x(),d.y()); reposition(); return true;
			} else if (event->type()==QEvent::MouseButtonRelease || event->type()==QEvent::UngrabMouse) {
				_sizing.reset();
			} else if(event->type()==QEvent::KeyPress) {
				const auto key=static_cast<QKeyEvent*>(event)->key();
				if(key==Qt::Key_Up || key==Qt::Key_Down) {
					const auto step=key==Qt::Key_Up ? 24 : -24; _desired=size()+QSize(step,step); reposition(); return true;
				}
			}
		}
		if (watched == _bar) {
			if (event->type() == QEvent::MouseButtonPress) {
				auto e = static_cast<QMouseEvent*>(event);
				if (e->button() == Qt::LeftButton) { _drag = e->globalPosition().toPoint() - mapToGlobal(QPoint()); return true; }
			} else if (event->type() == QEvent::MouseMove && _drag) {
				auto e = static_cast<QMouseEvent*>(event);
				const auto point = parentWidget()->mapFromGlobal(e->globalPosition().toPoint()) - *_drag;
				_position = point; reposition(); return true;
			} else if (event->type() == QEvent::MouseButtonRelease || event->type() == QEvent::UngrabMouse) {
				_drag.reset();
			}
		}
		return QWidget::eventFilter(watched, event);
	}
	void reposition() {
		const auto area = parentWidget()->rect().adjusted(6,6,-6,-6);
		resize(_desired.expandedTo(QSize(180,160)).boundedTo(area.size().expandedTo(QSize(1,1))));
		const auto right = std::max(area.left(), area.right()-width()+1);
		const auto bottom = std::max(area.top(), area.bottom()-height()+1);
		const auto target = _position.value_or(QPoint(right, _discussion ? area.top() : bottom));
		move(std::clamp(target.x(),area.left(),right), std::clamp(target.y(),area.top(),bottom));
	}
	std::shared_ptr<Handoff> _state;
	FeedSession _session;
	FeedEntry _row;
	qint64 _until = 0;
	bool _closed = false;
	bool _discussion = false;
	QLabel *_bar = nullptr, *_grip = nullptr;
	QSize _desired=QSize(228,324), _initial; std::optional<QPoint> _sizing;
	QToolButton *_play = nullptr, *_sound = nullptr, *_expand = nullptr;
	QTimer _tick;
	rpl::lifetime _lifetime;
	std::optional<QPoint> _drag, _position;
};

class Section final : public Window::SectionWidget {
public:
	Section(QWidget *parent, not_null<Window::SessionController*> window, Anchor anchor)
	: SectionWidget(parent, window)
	, _lease(Lease(window,anchor.feed))
	, _feed(*_lease->backend)
	, _prefs(session().settings().clipsPreferences())
	, _anchor(std::move(anchor))
	, _muted(_anchor.hadPlayback ? _anchor.wasMuted : _prefs.startMuted) {
		setFocusPolicy(Qt::StrongFocus);
		_handoff = _anchor.handoff;
		const auto dock = window->content()->findChild<QWidget*>(
			QStringLiteral("PawlygramClipMiniDock"), Qt::FindDirectChildrenOnly);
		if (dock && (!_handoff || _handoff->dock != dock)) static_cast<MiniDock*>(dock)->shut();
		_shell = new QWidget(this);
		auto body = new QVBoxLayout(_shell);
		body->setContentsMargins(0, 0, 0, 0);
		body->setSpacing(0);
		_header = new QWidget(_shell); _header->setObjectName(QStringLiteral("ClipsTabBar"));
		auto head = new QHBoxLayout(_header);
		head->setContentsMargins(5, 5, 5, 5);
		head->setSpacing(2);
		_back = button(head, T("Назад", "Back"), [=] { back(); });
		_back->setArrowType(Qt::LeftArrow);
		for (const auto tab : { FeedTab::ForYou, FeedTab::Friends, FeedTab::Liked }) {
			const auto text = tab == FeedTab::ForYou ? T("Для вас", "For You")
				: tab == FeedTab::Friends ? T("Друзья", "Friends") : T("Нравится", "Liked");
			const auto b = button(head, text, [=] { open(tab); });
			b->setCheckable(true);
			_tabs[int(tab)] = b;
		}
		head->addStretch();
		_menu = button(head, T("Меню клипа", "Clip menu"), [=] { menu(); });
		_menu->setText(QStringLiteral("⋯"));
		body->addWidget(_header);

		auto stage = _stage = new QWidget(_shell);
		stage->setObjectName(QStringLiteral("ClipsStage")); stage->setStyleSheet(QStringLiteral("#ClipsStage { background:black; }"));
		auto stack = new QStackedLayout(stage);
		stack->setStackingMode(QStackedLayout::StackAll);
		stack->setContentsMargins(0, 0, 0, 0);
		_player = new ClipPlayer(stage);
		_player->setMediaCache(AccountMediaCache(session()));
		_player->setAccessibleName(T("Проигрыватель клипов", "Clips player"));
		_player->installEventFilter(this);
		stack->addWidget(_player);
		_overlay = new QWidget(stage);
		_overlay->setAttribute(Qt::WA_TransparentForMouseEvents);
		auto center = new QVBoxLayout(_overlay);
		center->addStretch();
		_status = new QLabel(_overlay);
		_status->setAlignment(Qt::AlignCenter);
		_status->setWordWrap(true);
		_status->setTextFormat(Qt::PlainText);
		_status->setStyleSheet(QStringLiteral("color:white; background:rgba(0,0,0,150); padding:12px"));
		center->addWidget(_status, 0, Qt::AlignHCenter);
		center->addStretch();
		stack->addWidget(_overlay);
		stack->setCurrentWidget(_overlay);
		body->addWidget(stage, 1);
		_grid = new ClipGrid(_shell,T("Клип %1","Clip %1")); _grid->hide();
		_grid->setAccessibleName(T("Подборка клипов", "Clips collection"));
		_grid->allowed = [=] { return _gridVisible && _snapshot.permitted
			&& _snapshot.accessUntil > QDateTime::currentSecsSinceEpoch(); };
		_grid->accept = [this](const QString &key,const Clip &clip) {
			const auto i=std::find_if(_snapshot.entries.cbegin(),_snapshot.entries.cend(),
				[&](const FeedEntry &row){return row.key==key;});
			if (i==_snapshot.entries.cend()) return false;
			if (_feed.acceptResolved(*i,clip.id,clip.musicId)) return true;
			_feed.skipResolved(*i); return false;
		};
		_grid->selected = [=](QString key) {
			if (!_grid->allowed()) return;
			const auto i = std::find_if(_snapshot.entries.cbegin(), _snapshot.entries.cend(),
				[&](const FeedEntry &row) { return row.key == key; });
			if (i == _snapshot.entries.cend()) return;
			_index = int(i - _snapshot.entries.cbegin());
			_gridVisible = false;
			resolve();
		};
		_grid->more = [=] { if (_grid->allowed() && _snapshot.hasMore && !_snapshot.loading) _feed.more(); };
		body->addWidget(_grid, 1);

		_footer = new QWidget(_shell); _footer->setObjectName(QStringLiteral("ClipsActions"));
		auto footer = new QVBoxLayout(_footer);
		footer->setContentsMargins(8, 4, 8, 6);
		footer->setSpacing(2);
		auto senderLine = new QHBoxLayout();
		senderLine->setContentsMargins(0,0,0,0);
		_sender = button(senderLine,T("К исходному сообщению","Go to source message"),[=] {
			if (entry()) _feed.openSource(*entry());
		});
		_sender->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
		senderLine->addStretch();
		footer->addLayout(senderLine);
		_info = new QLabel(_footer);
		_info->setFocusPolicy(Qt::StrongFocus);
		_info->setAccessibleName(T("Подпись. Нажмите для разворота","Caption. Activate to expand"));
		_info->setTextFormat(Qt::PlainText);
		_info->setWordWrap(true);
		_info->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		_info->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
		_info->installEventFilter(this);
		footer->addWidget(_info);
		auto seekLine = new QHBoxLayout();
		_seekLeft = new QLabel(_footer); _seekRight = new QLabel(_footer);
		seekLine->addWidget(_seekLeft);
		_seek = new QSlider(Qt::Horizontal, _footer);
		_seek->setRange(0, 1000);
		_seek->setAccessibleName(T("Позиция видео", "Video position"));
		connect(_seek, &QSlider::sliderReleased, this, [=] {
			_player->seek(_player->duration() * _seek->value() / 1000);
		});
		connect(_seek, &QSlider::actionTriggered, this, [=](int action) {
			if (action != QAbstractSlider::SliderMove && !_seek->isSliderDown()) {
				_player->seek(_player->duration() * _seek->sliderPosition() / 1000);
			}
		});
		seekLine->addWidget(_seek,1); seekLine->addWidget(_seekRight); footer->addLayout(seekLine);
		auto controls = new QHBoxLayout();
		controls->setContentsMargins(0, 0, 0, 0);
		controls->setSpacing(1);
		_prev = button(controls, T("Предыдущий клип", "Previous clip"), [=] { step(-1); });
		_prev->setArrowType(Qt::UpArrow);
		_next = button(controls, T("Следующий клип", "Next clip"), [=] { step(1); });
		_next->setArrowType(Qt::DownArrow);
		_play = button(controls, T("Воспроизвести / приостановить", "Play / pause"), [=] { toggle(); });
		_mute = button(controls, T("Звук", "Sound"), [=] { mute(); });
		_slidePrev = button(controls, T("Предыдущее фото", "Previous photo"), [=] { _player->slide(-1); });
		_slidePrev->setArrowType(Qt::LeftArrow);
		_slideCount = new QLabel(_footer); controls->addWidget(_slideCount);
		_photoSeek = new QSlider(Qt::Horizontal,_footer);
		_photoSeek->setTracking(false); _photoSeek->setPageStep(1); _photoSeek->setMaximumWidth(110);
		_photoSeek->setAccessibleName(T("Номер фото","Photo number")); controls->addWidget(_photoSeek);
		connect(_photoSeek,&QSlider::valueChanged,this,[this](int value) {
			_player->slide(value-_player->slideIndex());
		});
		_slideNext = button(controls, T("Следующее фото", "Next photo"), [=] { _player->slide(1); });
		_slideNext->setArrowType(Qt::RightArrow);
		controls->addStretch();
		_like = button(controls, T("Нравится", "Like"), [=] { like(false); });
		_comment = button(controls, T("Обсуждение в Telegram", "Telegram discussion"),
			[=] {
				if (!entry()) return;
				const auto key = entry()->key;
				_feed.openComments(*entry(),[guard = QPointer<Section>(this),key] {
					if (guard && guard->entry() && guard->entry()->key == key) guard->mini(false);
				});
			});
		_comment->setText(QStringLiteral("✉"));
		_share = button(controls, T("Поделиться", "Share"), [=] { if (entry()) _feed.share(*entry()); });
		_share->setText(QStringLiteral("↗"));
		footer->addLayout(controls);
		_action = button(footer, {}, [=] {
			if (_snapshot.needsConsent) { _feed.openRules(); return; }
			if (entry()) { resolve(); return; }
			if (_snapshot.permitted && _snapshot.hasMore) { _feed.more(); return; }
			open(_tab, bool(_scope));
		});
		body->addWidget(_footer);
		_restore = new QToolButton(stage);
		_restore->setText(T("Показать кнопки", "Show controls"));
		connect(_restore, &QToolButton::clicked, this, [=] { clean(false); });
		_restore->hide();

		_click.setSingleShot(true);
		connect(&_click, &QTimer::timeout, this, [=] { if (_clean) clean(false); else toggle(); });
		_hold.setSingleShot(true);
		connect(&_hold, &QTimer::timeout, this, [=] {
			if (_pressed && _prefs.holdToSpeed && !_player->paused() && _clip) {
				_boost = true; _player->setBoost(true);
			}
		});
		_player->changed = [=] { transport(); };
		connect(&_watch, &QTimer::timeout, this, [=] {
			if (_snapshot.permitted && _snapshot.accessUntil <= QDateTime::currentSecsSinceEpoch()) {
				const auto tab = _tab;
				open(tab, !_shared.isEmpty());
				return;
			}
			if (_detached || !entry() || !_player->activelyViewing()) {
				if (_watching) { _watching = false; _feed.endViewing(); }
				return;
			}
			if (_prefs.preload) warmNeighbors();
			if (!_viewRecorded) {
				_viewRecorded = true;
				NoteJournal(session(), JournalEvent::MediaReady);
				_feed.markViewed(*entry());
			}
			if (!entry()) return;
			_watching = true;
			_feed.sample(*entry(), _player->position()/1000., _player->duration()/1000.,
				_player->slideIndex(), _player->slideCount(), _clip ? _clip->link : QUrl(), _clip ? _clip->author : QString());
		});
		_watch.start(450);
		connect(qApp,&QGuiApplication::applicationStateChanged,this,[this](Qt::ApplicationState state) {
			if (state!=Qt::ApplicationActive && !_detached) {
				_hold.stop(); _click.stop(); _pressed=false;
				if (_boost) { _boost=false; _player->setBoost(false); }
				_feed.endViewing(); _watching=false;
			}
		});
		auto shortcut = [=](Qt::Key key, auto action) {
			auto s = new QShortcut(QKeySequence(key), this);
			s->setContext(Qt::WidgetWithChildrenShortcut);
			s->setAutoRepeat(false);
			_shortcuts.push_back({key,s});
			connect(s, &QShortcut::activated, this, std::move(action));
		};
		shortcut(Qt::Key_Up, [=] { step(-1); });
		shortcut(Qt::Key_Down, [=] { step(1); });
		shortcut(Qt::Key_PageUp, [=] { step(-1); });
		shortcut(Qt::Key_PageDown, [=] { step(1); });
		shortcut(Qt::Key_Left, [=] { _player->slide(-1); });
		shortcut(Qt::Key_Right, [=] { _player->slide(1); });
		shortcut(Qt::Key_Space, [=] { toggle(); });
		shortcut(Qt::Key_M, [=] { mute(); });
		shortcut(Qt::Key_Escape, [=] { back(); });
		QObject::connect(qApp,&QApplication::focusChanged,this,[this](QWidget*,QWidget*) { shortcutFocus(); });
		Lang::Updated() | rpl::on_next([this] { retranslate(); }, lifetime());
		window->chatStyle()->paletteChanged() | rpl::on_next([=] { theme(); }, lifetime());
		theme();
		_tab = _anchor.tab;
		session().settings().clipsPreferencesValue() | rpl::on_next([=](Preferences prefs) {
			const auto previous = _prefs;
			_prefs = std::move(prefs);
			if (!_prefs.preload || previous.smallCache != _prefs.smallCache || previous.preferHD != _prefs.preferHD) forgetWarm();
			_player->setFit(_prefs.fitVideo);
			applyMaterials();
			if ((_tab == FeedTab::Friends && !_prefs.showFriends)
				|| (_tab == FeedTab::Liked && !_prefs.showLikes)) {
				open(FeedTab::ForYou);
			} else if (previous.preferHD != _prefs.preferHD && _clip) {
				_player->showClip(*_clip, _prefs.preferHD, _prefs.fitVideo, _muted);
			} else {
				render();
			}
		}, lifetime());
		open(_tab, true);
	}
	~Section() override {
		if (_lease->view == this) { _lease->receiver = {}; _lease->view.clear(); }
		if (_lease->controller) CancelMediaWarm(session());
		if (!_detached && _player) _player->changed = {};
		_resolve.reset();
	}
	bool showInternal(not_null<Window::SectionMemento*> m, const Window::SectionShow &) override {
		const auto target = dynamic_cast<Memento*>(m.get());
		if (!target || _detached || target->saved.handoff) return false;
		if (!target->saved.shared.isEmpty()) { _anchor = target->saved; open(_anchor.tab, true); }
		return true;
	}
	bool sameTypeAs(not_null<Window::SectionMemento*> m) override {
		return dynamic_cast<Memento*>(m.get()) != nullptr;
	}
	std::shared_ptr<Window::SectionMemento> createMemento() override {
		return std::make_shared<Memento>(Anchor{ _tab, entry() ? entry()->key : QString(),
			_player ? _player->position() : 0, _player ? _player->slideIndex() : 0,
			_shared, _peer, _message, {}, _scope, _scopeName, _lease,
			_muted, _player && _player->paused(), bool(_clip) });
	}
	bool floatPlayerHandleWheelEvent(QEvent *e) override {
		if (e->type() != QEvent::Wheel) return false;
		wheel(static_cast<QWheelEvent*>(e));
		return e->isAccepted();
	}
	QRect floatPlayerAvailableRect() override { return QRect(mapToGlobal(QPoint()), size()); }

protected:
	void resizeEvent(QResizeEvent *) override {
		_shell->setGeometry(rect());
		applyLift();
		_restore->adjustSize(); _restore->move(8, 8);
		renderMeta();
	}
	void paintEvent(QPaintEvent *e) override {
		if (animatingShow()) { Window::SectionWidget::paintEvent(e); return; }
		QPainter p(this); p.fillRect(e->rect(), st::dialogsBg);
	}
	void showFinishedHook() override { _shell->show(); render(); }
	void changeEvent(QEvent *e) override {
		Window::SectionWidget::changeEvent(e);
		if (_shell && _header && _footer && e->type() == QEvent::ApplicationPaletteChange) theme();
	}
	void wheelEvent(QWheelEvent *e) override { wheel(e); }
	bool eventFilter(QObject *watched, QEvent *event) override {
		if (watched == _info && event->type() == QEvent::MouseButtonRelease) {
			_expanded = !_expanded; renderMeta(); return true;
		}
		if (watched == _info && event->type() == QEvent::KeyPress) {
			const auto key = static_cast<QKeyEvent*>(event)->key();
			if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Space) {
				_expanded = !_expanded; renderMeta(); return true;
			}
		}
		if (watched != _player) return SectionWidget::eventFilter(watched, event);
		switch (event->type()) {
		case QEvent::Wheel: wheel(static_cast<QWheelEvent*>(event)); return event->isAccepted();
		case QEvent::MouseButtonPress: {
			const auto e = static_cast<QMouseEvent*>(event);
			if (e->button() != Qt::LeftButton) return false;
			_press = e->position(); _pressed = true; _swallowed = false;
			const auto edge = std::min<double>(160., _player->width()/3.);
			if (_press.x() <= edge || _press.x() >= _player->width() - edge) _hold.start(450);
			return true;
		}
		case QEvent::MouseMove: {
			const auto e = static_cast<QMouseEvent*>(event);
			if (_pressed && (e->position()-_press).manhattanLength() > QApplication::startDragDistance()) _hold.stop();
			return _pressed;
		}
		case QEvent::MouseButtonDblClick:
			_click.stop(); _hold.stop(); _swallowed = true;
			if (_prefs.doubleTap && _prefs.showLikes && !_clean) like(true); else toggle();
			return true;
		case QEvent::MouseButtonRelease: {
			auto e = static_cast<QMouseEvent*>(event);
			if (e->button() != Qt::LeftButton) return false;
			_pressed = false; _hold.stop();
			if (_boost) { _boost = false; _player->setBoost(false); return true; }
			if (_swallowed) { _swallowed = false; return true; }
			const auto delta = e->position() - _press;
			const auto threshold = std::max(24, QApplication::startDragDistance() * 2);
			if (std::abs(delta.y()) >= threshold && std::abs(delta.y()) > std::abs(delta.x())) {
				step(delta.y() < 0 ? 1 : -1);
			} else if (std::abs(delta.x()) >= threshold) {
				_player->slide(delta.x() < 0 ? 1 : -1);
			} else if (_prefs.doubleTap) _click.start(QApplication::doubleClickInterval());
			else if (_clean) clean(false); else toggle();
			return true;
		}
		case QEvent::Hide: case QEvent::UngrabMouse:
			_pressed = false; _hold.stop(); _click.stop();
			if (_boost) { _boost = false; _player->setBoost(false); }
			return false;
		default: return false;
		}
	}
private:
	template <typename Layout, typename F> QToolButton *button(Layout *layout, QString text, F action) {
		auto out = new QToolButton(_shell);
		out->setText(text); out->setAccessibleName(text); out->setToolTip(text);
		out->setCursor(Qt::PointingHandCursor);
		out->setFocusPolicy(Qt::StrongFocus);
		layout->addWidget(out);
		connect(out, &QToolButton::clicked, this, std::move(action));
		return out;
	}
	const FeedEntry *entry() const {
		return _snapshot.permitted && _index >= 0 && _index < _snapshot.entries.size()
			? &_snapshot.entries[_index] : nullptr;
	}
	void back() {
		if (_clean) { clean(false); return; }
		if (_scope && !_gridVisible) {
			_gridVisible = true; _resolve.reset(); _clip.reset(); _loaded.clear(); _localStatus.clear();
			_player->clear(); _feed.endViewing(); render(); return;
		}
		if (_scope) { open(FeedTab::ForYou); return; }
		controller()->showBackFromStack();
	}
	void openScope(RankScope scope, QString title) {
		_anchor = {}; _anchor.tab = FeedTab::ForYou; _anchor.scope = scope;
		_anchor.scopeName = std::move(title);
		open(FeedTab::ForYou, true);
	}
	void warmNeighbors() {
		if (_detached || _gridVisible || !entry() || !_player->activelyViewing()
			|| _snapshot.accessUntil <= QDateTime::currentSecsSinceEpoch()) return;
		QStringList target;
		QList<FeedEntry> neighbors;
		for (const int step : {1,-1}) {
			const auto i = _index+step;
			if (i < 0 || i >= _snapshot.entries.size() || (step < 0 && _prefs.smallCache)) continue;
			const auto &e = _snapshot.entries[i]; target.push_back(e.key); neighbors.push_back(e);
		}
		if (_warmIds == target) return;
		_warmIds = target;
		_warm = std::make_unique<QObject>();
		for (auto i = _near.begin(); i != _near.end();) {
			if (!target.contains(i.key())) i=_near.erase(i); else ++i;
		}
		for (const auto &row : neighbors) {
			if (_near.contains(row.key)) continue;
			ResolvePost(row.post, _warm.get(), [=](Page page) {
				if (page.clips.isEmpty() || !_prefs.preload || !_snapshot.permitted
					|| _snapshot.accessUntil <= QDateTime::currentSecsSinceEpoch() || !_warmIds.contains(row.key)) return;
				auto clip = std::move(page.clips.front());
				if (!_feed.acceptResolved(row,clip.id,clip.musicId)) { _feed.skipResolved(row); return; }
				_player->warm(clip,_prefs.preferHD,_prefs.videoCacheMB);
				_near.insert(row.key,std::move(clip));
			});
		}
	}
	void forgetWarm() {
		_warm.reset(); _near.clear(); _warmIds.clear(); _player->dropWarm();
	}
	void open(FeedTab tab, bool restoring = false) {
		++_revision; forgetWarm();
		if (!restoring) _anchor = {};
		_shared = _anchor.shared; _peer = _anchor.peer; _message = _anchor.message;
		_scope = _anchor.scope; _scopeName = _anchor.scopeName; _gridVisible = bool(_scope) && _anchor.key.isEmpty(); _grid->clearContent();
		_tab = (tab == FeedTab::Liked && !_prefs.showLikes)
			|| (tab == FeedTab::Friends && !_prefs.showFriends) ? FeedTab::ForYou : tab;
		const auto rev = _revision;
		_resolve.reset(); _clip.reset(); _snapshot = {}; _snapshot.loading = true;
		_advance = _retreat = false; _index = -1; _loaded.clear(); _localStatus.clear();
		_player->clear(); clean(false);
		auto receive = [=](const FeedSnapshot &snapshot) {
			if (rev != _revision) return;
			const auto old = entry() ? entry()->key : _anchor.key;
			const auto was = _index;
			_snapshot = snapshot;
			if (snapshot.permitted || !snapshot.loading) SetCacheAccess(session(),snapshot.permitted ? snapshot.accessUntil : 0);
			if (!_snapshot.permitted || _snapshot.entries.isEmpty()) {
				if (_detached) return;
				if (!_snapshot.permitted) { forgetWarm(); _grid->clearContent(); _export.reset(); }
				if (_handoff && _snapshot.needsConsent) { if (_handoff->dock) static_cast<MiniDock*>(_handoff->dock.data())->shut(); _handoff.reset(); }
				_resolve.reset(); _loaded.clear(); _clip.reset(); _index = -1;
				_player->clear(); render(); return;
			}
			const auto i = std::find_if(_snapshot.entries.cbegin(), _snapshot.entries.cend(),
				[&](const FeedEntry &row) { return row.key == (old.isEmpty() ? _snapshot.focusKey : old); });
			_index = (i == _snapshot.entries.cend()) ? std::clamp(was, 0, int(_snapshot.entries.size()) - 1)
				: int(i - _snapshot.entries.cbegin());
			if (_advance && _index + 1 < _snapshot.entries.size()) { ++_index; _advance = false; }
			if (_retreat && _index > 0) { --_index; _retreat = false; }
			if (!_snapshot.loading && !_snapshot.hasBefore) _retreat = false;
			if (!_snapshot.loading && !_snapshot.hasMore) _advance = false;
			if (_detached) return;
			if (!_gridVisible && _loaded != entry()->key) resolve(); else render();
		};
		_lease->view = this;
		_lease->receiver = std::move(receive);
		if (restoring && _anchor.feed == _lease && _lease->sequence
			&& (!_lease->last.permitted || _lease->last.accessUntil > QDateTime::currentSecsSinceEpoch())) {
			_lease->receiver(_lease->last);
		} else {
			const auto sequence = ++_lease->sequence;
			auto forward = [weak=std::weak_ptr<FeedLease>(_lease),sequence](const FeedSnapshot &snapshot) {
				if (const auto state=weak.lock(); state && state->sequence==sequence) {
					state->last = snapshot;
					if (state->view && state->receiver) {
						const auto notify = state->receiver;
						notify(state->last);
					}
				}
			};
			if (_scope) _feed.openScope(*_scope,std::move(forward));
			else if (_shared.isEmpty()) _feed.open(_tab,std::move(forward));
			else _feed.openShared(_shared,_peer,_message,std::move(forward));
		}
		render();
	}
	void resolve(bool recovering = false) {
		if (_detached) return;
		const auto row = entry();
		if (!row) return;
		_click.stop(); _hold.stop(); _boost = _pressed = _expanded = false;
		_watching = false; _feed.endViewing();
		_loaded = row->key;
		if (!recovering) _retryUsed = false;
		_resolving = true;
		_localStatus = T("Загрузка клипа…", "Loading clip…");
		_clip.reset(); _viewRecorded = false; _player->clear(true);
		if (auto handoff = std::exchange(_handoff, {}); handoff && handoff->dock && handoff->player) {
			auto dock = static_cast<MiniDock*>(handoff->dock.data());
			if (handoff->key == row->key && _snapshot.permitted && _feed.acceptResolved(*row,handoff->clip.id,handoff->clip.musicId)) {
				auto stage = _player->parentWidget();
				auto stack = static_cast<QStackedLayout*>(stage->layout());
				_player->changed = {};
				delete _player;
				_player = handoff->player;
				_player->setParent(stage); stack->insertWidget(0, _player);
				stack->setCurrentWidget(_overlay); _overlay->raise();
				_player->show(); _player->installEventFilter(this);
				_player->changed = [=] { transport(); };
				_muted = _player->muted(); _clip = handoff->clip; _localStatus.clear();
				_anchor.at = 0; _anchor.slide = 0; _anchor.handoff.reset(); _resolving = false;
				dock->shut(); render(); return;
			}
			dock->shut();
		}
		_resolve = std::make_unique<QObject>();
		auto complete = [=](Page result) {
			_resolving = false;
			if (!entry() || !_snapshot.permitted) return;
			if (result.clips.isEmpty()) {
				_localStatus = T("Не удалось открыть этот клип. Можно повторить или перейти дальше.",
					"This clip could not be opened. Retry or skip to the next clip.");
			} else {
				if (!_feed.acceptResolved(*entry(),result.clips.front().id,result.clips.front().musicId)) {
					_localStatus = T("Проверяем следующий клип…","Checking the next clip…");
					_feed.skipResolved(*entry()); render(); return;
				}
				_localStatus.clear();
				_clip = std::move(result.clips.front());
				_player->showClip(*_clip, _prefs.preferHD, _prefs.fitVideo, _muted);
				if (_anchor.hadPlayback && _anchor.wasPaused && _anchor.key == _loaded) _player->setPaused(true);
				if (!_anchor.key.isEmpty() && _anchor.key == _loaded && _anchor.slide > 0) {
					_player->slide(_anchor.slide);
				}
			}
			render();
		};
		if (const auto cached = _grid->cached(row->key); !recovering && cached) {
			Page page; page.clips.push_back(*cached); complete(std::move(page));
		} else if (!recovering && _near.contains(row->key)) {
			Page page; page.clips.push_back(_near.take(row->key)); complete(std::move(page));
		} else {
			ResolvePost(row->post, _resolve.get(), std::move(complete));
		}
		render();
	}
	void step(int delta) {
		if (!entry()) return;
		const auto next = _index + delta;
		if (next >= 0 && next < _snapshot.entries.size()) {
			_advance = false; _index = next; _anchor = {}; resolve();
		} else if (delta < 0 && _snapshot.hasBefore && !_retreat) {
			_retreat = true; _feed.before();
		} else if (delta > 0 && _snapshot.hasMore && !_advance) {
			_advance = true; _feed.more();
		}
	}
	void wheel(QWheelEvent *e) {
		if (entry() && e->modifiers() == Qt::ControlModifier) {
			const auto delta = e->pixelDelta().isNull() ? e->angleDelta().y()/120. : e->pixelDelta().y()/80.;
			_player->zoomBy(std::pow(1.16, std::clamp(delta,-4.,4.)),e->position()); e->accept(); return;
		}
		if (!entry() || e->modifiers() != Qt::NoModifier) { e->ignore(); return; }
		const auto pixels = e->pixelDelta();
		const auto angle = e->angleDelta();
		const auto raw = pixels.isNull() ? angle : pixels;
		const auto horizontal = std::abs(raw.x()) > std::abs(raw.y());
		if (horizontal && _player->slideCount() <= 1) { e->ignore(); return; }
		if (e->phase() == Qt::ScrollBegin || !_wheelTime.isValid() || _wheelTime.elapsed() > 270) {
			_wheelSum = 0; _wheelUsed = false;
		}
		_wheelTime.restart();
		_wheelSum += horizontal ? raw.x() : raw.y();
		if (!_wheelUsed && std::abs(_wheelSum) >= (pixels.isNull() ? 120 : 42)
			&& e->phase() != Qt::ScrollMomentum) {
			const auto direction = _wheelSum > 0 ? -1 : 1;
			if (horizontal) _player->slide(direction); else step(direction);
			_wheelSum = 0;
			// A high-resolution trackpad gesture can emit many updates/momentum
			// events; traditional wheel detents are intentionally independent.
			_wheelUsed = (e->phase() != Qt::NoScrollPhase);
		}
		e->accept();
	}
	void like(bool positiveOnly) {
		if (const auto row = entry(); row && _prefs.showLikes) {
			if (!positiveOnly || !_feed.liked(*row)) _feed.toggleLike(*row);
			render();
		}
	}
	void mute() { _muted = !_muted; _player->setMuted(_muted); transport(); }
	void toggle() { if (_clip) _player->setPaused(!_player->paused()); }
	void clean(bool value) {
		_clean = value; applyLift();
		_header->setVisible(!value); _footer->setVisible(!value);
		_restore->setVisible(value);
		if (value) { _restore->adjustSize(); _restore->raise(); }
	}
	void save(bool all) {
		if (!_clip || !entry() || !_clip->canSave || !_feed.canSave(*entry()) || _export) return;
		const auto clip = *_clip;
		const auto row = *entry();
		const auto slide = _player->slideIndex();
		auto guard = QPointer<Section>(this);
		const auto choose = [=](QString path) {
			if (!guard || path.isEmpty() || !entry() || row.key != entry()->key || _export || !_feed.canSave(row)) return;
			_export = SaveMedia(clip, slide, all, std::move(path), [=] {
				return guard && _snapshot.permitted && _snapshot.accessUntil > QDateTime::currentSecsSinceEpoch()
					&& _feed.canSave(row);
			}, [=](bool ok) {
				if (!guard) return;
				// Defer destruction until the completed network callback unwinds.
				QTimer::singleShot(0, this, [=] {
					_export.reset();
					controller()->showToast(ok ? T("Сохранено", "Saved") : T("Не удалось сохранить", "Could not save"));
				});
			});
		};
		if (all) {
			FileDialog::GetFolder(this, T("Папка для фотоальбома", "Choose folder for album"), {}, choose);
		} else {
			const auto video = clip.photos.isEmpty();
			QString digits;
			for (auto ch : clip.id) if (ch >= QChar('0') && ch <= QChar('9') && digits.size() < 24) digits += ch;
			const auto suffix = video ? QStringLiteral(".mp4") : QStringLiteral(".png");
			FileDialog::GetWritePath(this, T("Сохранить клип", "Save clip"),
				video ? QStringLiteral("MP4 (*.mp4)") : QStringLiteral("PNG (*.png)"),
				QStringLiteral("PawlyGram-") + digits + suffix, choose);
		}
	}
	void mini(bool navigateBack = true) {
		if (_detached || !entry() || !_clip || _snapshot.accessUntil <= QDateTime::currentSecsSinceEpoch()) return;
		const auto handoff = std::make_shared<Handoff>();
		handoff->player = _player; handoff->clip = *_clip; handoff->key = entry()->key;
		Anchor anchor; anchor.tab = _tab; anchor.key = entry()->key;
		anchor.shared = entry()->post; anchor.peer = entry()->peer; anchor.message = entry()->message;
		anchor.handoff = handoff;
		const auto row = *entry();
		_watch.stop(); _click.stop(); _hold.stop(); _feed.endViewing();
		forgetWarm(); _detached = true; _player->removeEventFilter(this); _player->changed = {};
		const auto window = controller();
		new MiniDock(window, handoff, row, _snapshot.accessUntil, !navigateBack, [=] {
			window->showSection(std::make_shared<Memento>(anchor));
		});
		if (navigateBack) window->showBackFromStack();
	}
	void menu() {
		auto popup = new QMenu(_menu);
		popup->setAttribute(Qt::WA_DeleteOnClose);
		if (const auto row = entry()) {
			const auto item = *row;
			auto act = [&](QString label, auto fn) { connect(popup->addAction(label), &QAction::triggered, this, fn); };
			const auto reason = _feed.reason(item);
			if (!reason.isEmpty()) {
				act(T("Почему этот клип?", "Why this clip?"), [=] { controller()->show(Ui::MakeInformBox(reason)); });
				act(T("Интересно", "Interesting"), [=] { _feed.mark(item,1); });
				act(T("Неинтересно", "Not interested"), [=] { _feed.mark(item,-1); });
				if (_clip) {
					const auto author = _clip->author;
					act(T("Скрыть автора", "Hide creator"), [=] {
						controller()->show(Ui::MakeConfirmBox({
							.text = T("Скрыть клипы этого автора из рекомендаций?", "Hide this creator from recommendations?"),
							.confirmed = [guard = QPointer<Section>(this),item,author] {
								if (guard) guard->_feed.hideAuthor(item,author);
							},
						}));
					});
				}
			}
			const auto topics = _feed.topics(item);
			if (!topics.isEmpty()) {
				auto byTopic = popup->addMenu(T("Клипы по теме", "Clips by topic"));
				for (const auto &[id,title] : topics) {
					connect(byTopic->addAction(title), &QAction::triggered, this,
						[this, id = id, title = title] { openScope({ RankScope::Kind::Topic, ClipId(id) },title); });
				}
			}
			if (_clip && _clip->musicId.toULongLong()) {
				const auto key = _clip->musicId.toULongLong();
				const auto title = _clip->musicTitle;
				act(T("Клипы с этим звуком", "Clips with this sound"), [=] {
					openScope({RankScope::Kind::Sound, key},title);
				});
			}
			if (_scope && !_gridVisible) act(T("К сетке подборки", "View collection grid"), [=] { back(); });
			if (_clip && _clip->canSave && _feed.canSave(item) && !_export) {
				act(_clip->photos.isEmpty() ? T("Сохранить видео…", "Save video…") : T("Сохранить текущее фото…", "Save current photo…"),
					[=] { save(false); });
				if (_clip->photos.size() > 1) act(T("Сохранить все фото…", "Save all photos…"), [=] { save(true); });
			}
			if (_clip) act(T("Смотреть поверх чатов", "Watch in chats"), [=] { mini(); });
			if (item.channelPost > 0) {
				act(T("Пожаловаться на клип…", "Report clip…"), [=] { _feed.report(item); });
				if (_clip) AddUnlistAction(popup,controller(),item.channelPost,_clip->id,
					[guard = QPointer<Section>(this), item] { if (guard) guard->_feed.withdraw(item.channelPost); });
			}
			if (CanReview(controller(), item.peer, item.message, item.post)) act(T("Модерация", "Review submission"),
				[=] { ShowReview(controller(), item.peer, item.message, item.post); });
			if (item.message || item.channelPost) act(T("К исходному сообщению", "Go to source message"),
				[=] { _feed.openSource(item); });
			if (_feed.canSave(item)) act(T("Скопировать ссылку", "Copy link"), [=] { QApplication::clipboard()->setText(item.post.toString()); });
			act(T("Открыть в TikTok", "Open in TikTok"), [=] {
				if (!CanonicalPost(item.post.toString()).isEmpty()) QDesktopServices::openUrl(item.post);
			});
			act(T("Чистый экран", "Clear display"), [=] { clean(true); });
			popup->addSeparator();
		}
		connect(popup->addAction(T("Обновить ленту", "Refresh feed")), &QAction::triggered,
			this, [=] { open(_tab); });
		connect(popup->addAction(T("Настройки клипов", "Clips settings")), &QAction::triggered,
			this, [=] { controller()->showSettings(Settings::PawlyGramClipsId()); });
		popup->popup(_menu->mapToGlobal(QPoint(0, _menu->height())));
	}
	void applyLift() {
		if (!_stage || !_stage->layout()) return;
		const auto gap = _prefs.liftVideo && !_clean ? std::clamp(height()/18, 8, 54) : 0;
		_stage->layout()->setContentsMargins(0,0,0,gap);
	}
	void applyMaterials() {
		if (!_header || !_footer) return;
		if (WindowsHighContrast()) {
			_header->setStyleSheet({}); _footer->setStyleSheet({}); applyLift(); return;
		}
		const auto bg = st::windowBg->c.name();
		const auto tone = st::windowBgOver->c.name();
		const auto line = st::windowFg->c;
		const auto border = QStringLiteral("rgba(%1,%2,%3,36)").arg(line.red()).arg(line.green()).arg(line.blue());
		_header->setStyleSheet(_prefs.glassTabs
			? QStringLiteral("#ClipsTabBar {background:%1;border-bottom:1px solid %2;}").arg(tone,border)
			: QStringLiteral("#ClipsTabBar {background:%1;border:0;}").arg(bg));
		_footer->setStyleSheet(_prefs.glassActions
			? QStringLiteral("#ClipsActions {background:%1;border-top:1px solid %2;}").arg(tone,border)
			: QStringLiteral("#ClipsActions {background:%1;border:0;}").arg(bg));
		applyLift();
	}
	void theme() {
		if (WindowsHighContrast()) {
			_shell->setStyleSheet({}); _shell->setPalette(QApplication::palette());
			_shell->setAutoFillBackground(true); applyMaterials(); return;
		}
		auto p = _shell->palette();
		p.setColor(QPalette::Window, st::windowBg->c);
		p.setColor(QPalette::Button, st::windowBg->c);
		p.setColor(QPalette::WindowText, st::windowFg->c);
		p.setColor(QPalette::ButtonText, st::windowFg->c);
		p.setColor(QPalette::Highlight, st::activeButtonBg->c);
		_shell->setPalette(p); _shell->setAutoFillBackground(true);
		_shell->setStyleSheet(QStringLiteral(
			"QToolButton {padding: 4px; border: 1px solid transparent; border-radius: 5px;}"
			"QToolButton:hover {background:%1;} QToolButton:checked {color:%2; background:%1;}"
			"QToolButton:focus {border:1px solid %2;}")
			.arg(st::windowBgOver->c.name(), st::activeButtonBg->c.name()));
		applyMaterials();
	}
	void retranslate() {
		const auto tab = [](QToolButton *button,QString text) {
			button->setText(text); button->setAccessibleName(text); button->setToolTip(text);
		};
		const auto label = [](QToolButton *button,QString text) { button->setAccessibleName(text); button->setToolTip(text); };
		tab(_tabs[0],T("Для вас","For You")); tab(_tabs[1],T("Друзья","Friends")); tab(_tabs[2],T("Нравится","Liked"));
		label(_back,T("Назад","Back")); label(_menu,T("Меню клипа","Clip menu"));
		label(_prev,T("Предыдущий клип","Previous clip")); label(_next,T("Следующий клип","Next clip"));
		label(_comment,T("Обсуждение в Telegram","Telegram discussion")); label(_share,T("Поделиться","Share"));
		label(_like,T("Нравится","Like")); label(_mute,T("Звук","Sound")); label(_play,T("Воспроизвести / приостановить","Play / pause"));
		label(_slidePrev,T("Предыдущее фото","Previous photo")); label(_slideNext,T("Следующее фото","Next photo"));
		tab(_restore,T("Показать кнопки","Show controls"));
		_seek->setAccessibleName(T("Позиция видео","Video position")); render();
	}
	void shortcutFocus() {
		const auto focus = QApplication::focusWidget();
		const auto button = qobject_cast<QAbstractButton*>(focus);
		const auto slider = qobject_cast<QAbstractSlider*>(focus);
		for (const auto &[key,shortcut] : _shortcuts) {
			const auto editor = slider || focus == _info || (button && key == Qt::Key_Space);
			shortcut->setEnabled(key == Qt::Key_Escape || (!_gridVisible && !editor));
		}
	}
	void renderMeta() {
		if (!_clip || !_info) { if (_info) _info->hide(); if (_sender) _sender->hide(); return; }
		const auto row = entry();
		const auto sender = row && !row->localOnly && row->message > 0 && !row->sender.isEmpty()
			&& (_tab == FeedTab::Friends || !_shared.isEmpty());
		_sender->setVisible(sender);
		if (sender) {
			const auto title = _sender->fontMetrics().elidedText(row->sender,Qt::ElideRight,std::max(96,width()-68));
			const auto when = row->sentAt > 0
				? QLocale(Lang::LanguageIdOrDefault(Lang::Id())).toString(
					QDateTime::fromSecsSinceEpoch(row->sentAt).toLocalTime(),QLocale::ShortFormat)
				: QString();
			_sender->setText(title + (width() >= 500 && !when.isEmpty() ? QStringLiteral(" · ")+when : QString()) + QStringLiteral("  ↗"));
			_sender->setToolTip(row->sender + (when.isEmpty() ? QString() : QStringLiteral(" · ")+when));
			_sender->setAccessibleName(T("К сообщению: ","Go to message from ")+row->sender);
			auto peer = row->senderPeer ? session().data().peerLoaded(PeerId(row->senderPeer)) : nullptr;
			_sender->setIcon(peer && HasSupporterBadge(peer) ? QIcon(QPixmap::fromImage(SupporterMark())) : QIcon());
		}
		QStringList lines;
		if (sender && _prefs.showShareNotes && !row->note.isEmpty()) lines << row->note;
		lines << (_clip->author + (_clip->handle.isEmpty() ? QString() : QStringLiteral("  @") + _clip->handle));
		if (!_clip->caption.isEmpty()) lines << _clip->caption;
		if (_prefs.showMusic && !_clip->musicTitle.isEmpty()) {
			lines << (QStringLiteral("♫ ") + _clip->musicTitle + QStringLiteral("  ") + _clip->musicArtist);
		}
		const auto full = lines.join(QChar('\n'));
		_info->setToolTip(full);
		if (!_expanded) {
			for (auto &line : lines) {
				line.replace(QChar('\n'), QChar(' '));
				line = _info->fontMetrics().elidedText(line, Qt::ElideRight, std::max(12, width() - 24));
			}
		}
		_info->setMaximumHeight(_expanded ? std::max(52, height()/3) : 78);
		_info->setText(lines.join(QChar('\n'))); _info->show();
	}
	void transport() {
		if (!_play || _detached) return;
		const auto isReady = _player->status() == ClipPlayer::Status::Ready;
		const auto isFailed = _player->status() == ClipPlayer::Status::Failed;
		if (isFailed && !_retryUsed && entry() && _clip && !_gridVisible) {
			_retryUsed = true;
			const auto key = _loaded; const auto revision = _revision;
			NoteJournal(session(), JournalEvent::MediaFailed);
			QTimer::singleShot(0, this, [=] {
				if (!_detached && entry() && entry()->key == key && _revision == revision
					&& _snapshot.accessUntil > QDateTime::currentSecsSinceEpoch()) {
					NoteJournal(session(), JournalEvent::PlaybackRetry);
					resolve(true);
				}
			});
		}
		const auto playback = _player->status() == ClipPlayer::Status::Loading
			? T("Буферизация…", "Buffering…") : isFailed
			? T("Не удалось воспроизвести клип", "This clip could not be played") : QString();
		const auto text = !_snapshot.permitted && _snapshot.status.isEmpty() && _snapshot.loading ? T("Проверяем доступ…", "Checking access…")
			: !_snapshot.permitted ? _snapshot.status
			: !_localStatus.isEmpty() ? _localStatus
			: !playback.isEmpty() ? playback : entry() ? QString() : _snapshot.status;
		_status->setText(text); _status->setVisible(!text.isEmpty());
		_action->setText(_snapshot.needsConsent ? T("Открыть правила", "Open clip rules")
			: _snapshot.permitted && _snapshot.hasMore && !entry() ? T("Загрузить ещё", "Load more") : T("Повторить", "Retry"));
		_action->setAccessibleName(_action->text());
		_action->setVisible(!_snapshot.loading && (_snapshot.needsConsent || !entry() || isFailed || (!_clip && !_resolving && !_localStatus.isEmpty())));
		_play->setIcon(style()->standardIcon(_player->paused() ? QStyle::SP_MediaPlay : QStyle::SP_MediaPause));
		_mute->setIcon(style()->standardIcon(_muted ? QStyle::SP_MediaVolumeMuted : QStyle::SP_MediaVolume));
		const auto d = _player->duration();
		const auto scrub = _prefs.scrub && _player->paused() && d > 0;
		_seek->setVisible(scrub); _seekLeft->setVisible(scrub); _seekRight->setVisible(scrub);
		if (scrub) {
			const auto clock=[](qint64 ms) {
				const auto seconds = std::max<qint64>(0,ms/1000);
				return QStringLiteral("%1:%2").arg(seconds/60).arg(seconds%60,2,10,QChar('0'));
			};
			_seekLeft->setText(clock(_seek->isSliderDown() ? d*_seek->sliderPosition()/1000 : _player->position()));
			_seekRight->setText(clock(d));
		}
		if (d > 0 && !_seek->isSliderDown()) _seek->setValue(int(std::clamp<qint64>(_player->position(), 0, d) * 1000/d));
		const auto n = _player->slideCount();
		const auto i = _player->slideIndex();
		_slidePrev->setVisible(n > 1); _slideNext->setVisible(n > 1); _slideCount->setVisible(n > 1);
		{
			const QSignalBlocker block(_photoSeek);
			_photoSeek->setRange(0,std::max(0,n-1));
			if (!_photoSeek->isSliderDown()) _photoSeek->setValue(i);
			_photoSeek->setVisible(n>1 && width()>=450);
		}
		_slidePrev->setEnabled(i > 0); _slideNext->setEnabled(i + 1 < n);
		_slideCount->setText(QStringLiteral("%1/%2").arg(i + 1).arg(n));
		if (isReady && !_anchor.key.isEmpty() && entry() && _anchor.key == entry()->key) {
			const auto at = _anchor.at;
			_anchor = {};
			if (d > 0 && at > 0) _player->seek(at);
		}
		
	}
	void render() {
		if (!_play || _detached) return;
		shortcutFocus();
		const auto has = entry() != nullptr;
		const auto grid = _gridVisible && _snapshot.permitted && !_snapshot.entries.isEmpty();
		_grid->setVisible(grid);
		_stage->setVisible(!grid);
		if (grid) {
			_grid->setAccessibleName(_scopeName.isEmpty() ? T("Подборка клипов", "Clips collection") : _scopeName);
			GridSnapshot page; page.permitted = _snapshot.permitted;
			page.loading = _snapshot.loading; page.hasMore = _snapshot.hasMore;
			page.entries.reserve(_snapshot.entries.size());
			for (const auto &row : _snapshot.entries) page.entries.push_back({row.key,row.post,row.sender});
			_grid->updateRows(page, _prefs.preload);
		}
		_footer->setVisible(!grid && !_clean);
		_tabs[1]->setVisible(_prefs.showFriends); _tabs[2]->setVisible(_prefs.showLikes);
		for (int i = 0; i != 3; ++i) _tabs[i]->setChecked(i == int(_tab));
		_prev->setEnabled(has && (_index > 0 || _snapshot.hasBefore));
		_next->setEnabled(has && (_index + 1 < _snapshot.entries.size() || _snapshot.hasMore));
		_play->setEnabled(_clip.has_value()); _mute->setEnabled(_clip.has_value());
		_like->setVisible(has && _prefs.showLikes); _comment->setVisible(has && _prefs.showComments);
		_share->setVisible(has && _feed.canSave(*entry()));
		if (has) {
			const auto count = _prefs.showCounts ? _feed.commentCount(*entry()) : std::nullopt;
			_comment->setText(QStringLiteral("✉") + (count ? QStringLiteral(" ")+Count(*count) : QString()));
			_share->setText(QStringLiteral("↗") + ((_prefs.showCounts && _clip && _clip->counts[2]) ? QStringLiteral(" ")+Count(*_clip->counts[2]) : QString()));
			const auto heart = _feed.liked(*entry()) ? QStringLiteral("♥") : QStringLiteral("♡");
			_like->setText(heart + ((_clip && _prefs.showCounts && _clip->counts[0]) ? QStringLiteral(" ") + Count(*_clip->counts[0]) : QString()));
		}
		renderMeta(); transport();
	}
	std::shared_ptr<FeedLease> _lease;
	FeedSession &_feed;
	Preferences _prefs;
	std::shared_ptr<Handoff> _handoff;
	bool _detached = false;
	Anchor _anchor;
	FeedTab _tab = FeedTab::ForYou;
	FeedSnapshot _snapshot;
	std::unique_ptr<QObject> _resolve, _export, _warm;
	QHash<QString,Clip> _near; QStringList _warmIds;
	std::optional<Clip> _clip;
	ClipGrid *_grid = nullptr;
	QWidget *_stage = nullptr;
	std::optional<RankScope> _scope; QString _scopeName; bool _gridVisible = false;
	QWidget *_shell = nullptr, *_header = nullptr, *_footer = nullptr, *_overlay = nullptr;
	QPointer<ClipPlayer> _player;
	QLabel *_status = nullptr, *_info = nullptr, *_slideCount = nullptr;
	QToolButton *_back = nullptr, *_menu = nullptr, *_prev = nullptr, *_next = nullptr, *_play = nullptr,
		*_mute = nullptr, *_sender = nullptr, *_slidePrev = nullptr, *_slideNext = nullptr, *_like = nullptr,
		*_comment = nullptr, *_share = nullptr, *_restore = nullptr, *_action = nullptr;
	std::array<QToolButton*,3> _tabs = {};
	std::vector<std::pair<Qt::Key,QShortcut*>> _shortcuts;
	QSlider *_seek = nullptr, *_photoSeek = nullptr; QLabel *_seekLeft = nullptr, *_seekRight = nullptr;
	QTimer _click, _hold, _watch;
	bool _watching = false, _resolving = false, _retryUsed = false;
	QString _loaded, _localStatus;
	QPointF _press;
	QElapsedTimer _wheelTime;
	int _index = -1, _wheelSum = 0;
	quint64 _revision = 0;
	QUrl _shared; quint64 _peer = 0; int _message = 0;
	bool _muted = false, _advance = false, _retreat = false, _expanded = false, _viewRecorded = false;
	bool _clean = false, _pressed = false, _swallowed = false, _boost = false, _wheelUsed = false;
};

object_ptr<Window::SectionWidget> Memento::createWidget(QWidget *parent,
		not_null<Window::SessionController*> controller, Window::Column column, const QRect &geometry) {
	if (column == Window::Column::Third) return nullptr;
	auto result = object_ptr<Section>(parent, controller, saved);
	result->setGeometry(geometry);
	return result;
}
} // namespace
std::shared_ptr<Window::SectionMemento> MakeSection() { return std::make_shared<Memento>(); }
std::shared_ptr<Window::SectionMemento> MakeSection(QUrl target, quint64 peer, int message) {
	Anchor anchor; anchor.tab = FeedTab::Friends; anchor.shared = std::move(target); anchor.peer = peer; anchor.message = message;
	return std::make_shared<Memento>(std::move(anchor));
}
} // namespace Pawlygram::Clips
