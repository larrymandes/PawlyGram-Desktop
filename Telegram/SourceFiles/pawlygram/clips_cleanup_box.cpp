// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_cleanup_box.h"

#include "pawlygram/clips_privacy.h"
#include "apiwrap.h"
#include "data/data_channel.h"
#include "data/data_session.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "mtproto/sender.h"
#include "ui/boxes/confirm_box.h"
#include "ui/widgets/labels.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"

#include <functional>
#include <utility>
#include <QtCore/QTimer>
#include <QtGui/QGuiApplication>

namespace Pawlygram::Clips {
namespace {
using namespace Privacy;
using Rows = std::vector<Message>;

QString L(const char *ru, const char *en) {
	return QString::fromUtf8(Lang::Id().startsWith(u"ru") ? ru : en);
}

Peer Convert(const MTPPeer &peer) {
	switch (peer.type()) {
	case mtpc_peerUser: return { Peer::Type::User, BareId(peer.c_peerUser().vuser_id().v) };
	case mtpc_peerChat: return { Peer::Type::Chat, BareId(peer.c_peerChat().vchat_id().v) };
	case mtpc_peerChannel: return { Peer::Type::Channel, BareId(peer.c_peerChannel().vchannel_id().v) };
	}
	return {};
}

Message Convert(const MTPMessage &value) {
	auto row = Message();
	if (value.type() == mtpc_messageEmpty) {
		row.id = value.c_messageEmpty().vid().v;
	} else if (value.type() == mtpc_messageService) {
		row.id = value.c_messageService().vid().v;
		row.kind = Message::Kind::Service;
	} else if (value.type() == mtpc_message) {
		const auto &m = value.c_message();
		row.kind = Message::Kind::Normal;
		row.id = m.vid().v;
		row.chat = Convert(m.vpeer_id());
		if (const auto p = m.vfrom_id()) row.from = Convert(*p);
		if (const auto r = m.vreply_to(); r && r->type() == mtpc_messageReplyHeader) {
			const auto &h = r->c_messageReplyHeader();
			if (const auto x = h.vreply_to_peer_id()) row.replyPeer = Convert(*x);
			if (const auto x = h.vreply_to_top_id()) row.top = x->v;
			if (const auto x = h.vreply_to_msg_id()) row.reply = x->v;
		}
		if (const auto f = m.vfwd_from()) {
			const auto &h = f->c_messageFwdHeader();
			if (const auto p = h.vfrom_id()) row.forwardedFrom = Convert(*p);
			row.channelPost = h.vchannel_post().value_or_empty();
			row.text = qs(m.vmessage());
		}
	}
	return row;
}

std::optional<Rows> ReadRows(const MTPmessages_Messages &value) {
	const auto read = [](const auto &list) -> std::optional<Rows> {
		if (list.v.size() > Limit) return {};
		auto rows = Rows();
		rows.reserve(list.v.size());
		for (const auto &m : list.v) rows.push_back(Convert(m));
		return rows;
	};
	switch (value.type()) {
	case mtpc_messages_messages: return read(value.c_messages_messages().vmessages());
	case mtpc_messages_messagesSlice: return read(value.c_messages_messagesSlice().vmessages());
	case mtpc_messages_channelMessages: return read(value.c_messages_channelMessages().vmessages());
	}
	return {}; // notModified does not prove an empty page or a deletion.
}

std::optional<uint64> AccessHash(const MTPVector<MTPChat> &chats, BareId id) {
	for (const auto &item : chats.v) {
		if (item.type() != mtpc_channel) continue;
		const auto &c = item.c_channel();
		if (BareId(c.vid().v) == id && !c.is_min() && c.vaccess_hash()) {
			return c.vaccess_hash()->v;
		}
	}
	return {};
}

class Cleanup final : public QObject {
public:
	Cleanup(not_null<Ui::GenericBox*> box, not_null<Window::SessionController*> controller)
	: QObject(box)
	, _box(box)
	, _controller(base::make_weak(controller))
	, _session(base::make_weak(&controller->session()))
	, _owner(controller->session().userId().bare)
	, _api(&controller->session().mtp()) {
		_box->setTitle(rpl::single(L("Мои комментарии", "My comments")));
		_label = _box->addRow(object_ptr<Ui::FlatLabel>(_box, QString(), st::boxLabel));
		_timeout.setSingleShot(true);
		connect(&_timeout, &QTimer::timeout, this, [this] { fail(); });
		_box->boxClosing() | rpl::on_next([this] {
			_stage = Stage::Closed;
			cancel();
		}, _box->lifetime());
		show(Stage::Intro);
	}

private:
	enum class Stage { Intro, Scan, Preview, Confirm, Deleting, Done, Failed, Closed };
	bool live() const {
		return _stage != Stage::Closed && _controller && _session
			&& &_controller->session() == _session.get() && _session->userId().bare == _owner;
	}
	bool foreground() const {
		return live() && _box->isVisible() && _box->window()->isActiveWindow()
			&& QGuiApplication::applicationState() == Qt::ApplicationActive;
	}
	void cancel() {
		++_ticket;
		_timeout.stop();
		if (_request) _api.request(std::exchange(_request, 0)).cancel();
	}
	void fail() {
		cancel();
		if (_stage != Stage::Closed) show(Stage::Failed);
	}
	template <typename Request, typename Callback>
	void rpc(Request query, Callback callback) {
		if (!live()) { fail(); return; }
		const auto ticket = ++_ticket;
		_timeout.start((_stage == Stage::Deleting) ? 60000 : 45000);
		_request = _api.request(std::move(query)).done(
			[this, ticket, cb = std::move(callback)](const typename Request::ResponseType &result) {
				if (ticket != _ticket || _stage == Stage::Closed) return;
				_request = 0;
				_timeout.stop();
				if (!live()) { fail(); return; }
				cb(result);
			}).fail([this, ticket] {
				if (ticket == _ticket) fail();
			}).handleFloodErrors().send();
	}
	MTPInputChannel group() const {
		return MTP_inputChannel(MTP_long(Group), MTP_long(_hash));
	}
	void show(Stage value) {
		_stage = value;
		const auto account = L("Аккаунт Telegram: %1", "Telegram account: %1").arg(qulonglong(_owner));
		const auto counts = L("Проверено: %1. Найдено: %2. Пропущено неподтверждённых: %3.",
			"Checked: %1. Found: %2. Unverified threads skipped: %3.").arg(_checked).arg(_total).arg(_unverified);
		QString body;
		switch (value) {
		case Stage::Intro: body = L("Найдём ваши комментарии, голосовые и стикеры под клипами. Сначала покажем количество. Согласие на Клипы не нужно. Чаты и чужие сообщения не затрагиваются.",
			"Find your comments, voice messages and stickers under clips. Review the count first. Clips consent is not required. Private chats and other people's messages stay untouched."); break;
		case Stage::Scan: body = L("Идёт поиск. Ничего не удалено.", "Searching. Nothing has been deleted.") + u"\n"_q + counts; break;
		case Stage::Preview: body = counts + u"\n"_q + L("Пересланные копии, скриншоты и чужие ответы сохранятся. Согласие на Клипы не изменится.",
			"Forwarded copies, screenshots and other people's replies may remain. Clips consent won't change."); break;
		case Stage::Confirm: body = L("Удалить для всех в Telegram ваши комментарии и ответы: %1? Это нельзя отменить.",
			"Delete your %1 matching comments and replies for everyone in Telegram? This cannot be undone.").arg(_total); break;
		case Stage::Deleting: body = (_stop ? L("Останавливаем…", "Stopping…") : L("Идёт удаление…", "Deleting…"))
			+ u"\n"_q + L("Обработано: %1 из %2. Подтверждено удалений: %3.", "Processed: %1 of %2. Confirmed deletions: %3.").arg(_attempted).arg(_total).arg(_gone); break;
		case Stage::Done: body = L("Подтверждено удалений: %1 из %2.", "Confirmed deletions: %1 of %2.").arg(_gone).arg(_total);
			if (_gone != _total) body += u"\n"_q + L("Некоторые комментарии остались.", "Some comments remain."); break;
		case Stage::Failed: body = L("Проверка прервана. Подтверждено удалений: %1. Повторите поиск позже, чтобы увидеть оставшиеся комментарии.",
			"Check interrupted. Confirmed deletions: %1. Search again later to see what remains.").arg(_gone); break;
		case Stage::Closed: return;
		}
		_label->setText(account + u"\n\n"_q + body);
		_box->clearButtons();
		if (value == Stage::Intro || value == Stage::Done || value == Stage::Failed) {
			_box->addButton(rpl::single(L("Найти комментарии", "Find comments")), [this] { begin(); });
		} else if (value == Stage::Preview && _total) {
			_box->addButton(rpl::single(L("Удалить найденные", "Delete matches")), [this] {
				if (_stage == Stage::Preview && live()) show(Stage::Confirm);
			}, st::attentionBoxButton);
		} else if (value == Stage::Confirm) {
			_box->addButton(rpl::single(L("Удалить для всех", "Delete for everyone")), [this] {
				if (_stage == Stage::Confirm && foreground()) {
					show(Stage::Deleting);
					erasePage();
				}
			}, st::attentionBoxButton);
			_box->addButton(tr::lng_cancel(), [this] { if (_stage == Stage::Confirm) show(Stage::Preview); });
			return;
		} else if (value == Stage::Deleting && !_stop) {
			_box->addButton(rpl::single(L("Остановить", "Stop")), [this] { _stop = true; show(Stage::Deleting); });
		}
		_box->addButton(tr::lng_close(), [this] { _box->closeBox(); });
	}
	void begin() {
		if (!live() || (_stage != Stage::Intro && _stage != Stage::Done && _stage != Stage::Failed)) return;
		cancel();
		_hash = _offset = 0;
		_checked = _unverified = _total = _attempted = _gone = 0;
		_nextPage = 0;
		_pages.clear();
		_stop = false;
		show(Stage::Scan);
		rpc(MTPcontacts_ResolveUsername(MTP_flags(0), MTP_string("pawlygramvideos"), MTP_string()),
			[this](const MTPcontacts_ResolvedPeer &result) {
				const auto &r = result.c_contacts_resolvedPeer();
				const auto token = AccessHash(r.vchats(), Source);
				if (!token || Convert(r.vpeer()) != Peer{ Peer::Type::Channel, Source }) { fail(); return; }
				rpc(MTPchannels_GetFullChannel(MTP_inputChannel(MTP_long(Source), MTP_long(*token))),
					[this](const MTPmessages_ChatFull &full) {
						const auto &r = full.c_messages_chatFull();
						if (r.vfull_chat().type() != mtpc_channelFull) { fail(); return; }
						const auto &f = r.vfull_chat().c_channelFull();
						const auto hash = AccessHash(r.vchats(), Group);
						if (!hash || BareId(f.vid().v) != Source || !f.vlinked_chat_id()
							|| BareId(f.vlinked_chat_id()->v) != Group) { fail(); return; }
						_hash = *hash;
						scan();
					});
			});
	}
	void read(const Ids &ids, std::function<void(const Rows&)> done) {
		if (ids.empty()) { done({}); return; }
		if (ids.size() > Limit || *ids.begin() <= 0) { fail(); return; }
		auto keys = QVector<MTPInputMessage>();
		for (const auto id : ids) keys.push_back(MTP_inputMessageID(MTP_int(id)));
		rpc(MTPchannels_GetMessages(group(), MTP_vector<MTPInputMessage>(std::move(keys))),
			[this, done = std::move(done)](const MTPmessages_Messages &v) {
				if (const auto rows = ReadRows(v)) done(*rows);
				else fail();
			});
	}
	void scan() {
		if (_stage != Stage::Scan) return;
		rpc(MTPmessages_Search(MTP_flags(MTPmessages_Search::Flag::f_from_id),
			MTP_inputPeerChannel(MTP_long(Group), MTP_long(_hash)), MTP_string(), MTP_inputPeerSelf(),
			MTP_inputPeerEmpty(), MTP_vector<MTPReaction>(), MTP_int(0), MTP_inputMessagesFilterEmpty(),
			MTP_int(0), MTP_int(0), MTP_int(_offset), MTP_int(0), MTP_int(Limit), MTP_int(0), MTP_int(0), MTP_long(0)),
			[this](const MTPmessages_Messages &v) {
				const auto rows = ReadRows(v);
				auto scanned = Ids();
				if (!rows) { fail(); return; }
				const auto candidates = Candidates(_owner, _offset, *rows, scanned);
				if (!candidates) { fail(); return; }
				auto ids = Ids();
				for (const auto &[id, root] : *candidates) ids.insert(root);
				read(ids, [this, rows = *rows](const Rows &roots) {
					const auto page = Verify(_owner, _offset, rows, roots);
					if (!page) { fail(); return; }
					_checked += page->checked;
					_unverified += page->unresolved;
					_total += page->targets.size();
					if (!page->targets.empty()) _pages.push_back(page->targets);
					_offset = page->next;
					if (!_offset) { show(Stage::Preview); return; }
					show(Stage::Scan);
					QTimer::singleShot(300, this, [this] { scan(); });
				});
			});
	}
	void erasePage() {
		if (_stage != Stage::Deleting) return;
		if (!foreground() || _stop || _nextPage == _pages.size()) { show(Stage::Done); return; }
		const auto &approved = _pages[_nextPage];
		auto ids = Ids();
		for (const auto &[id, root] : approved) ids.insert(id);
		read(ids, [this](const Rows &fresh) {
			if (_stage != Stage::Deleting) return;
			// Confirmed preview is bound to the session, exact peer and root.
			const auto &approved = _pages[_nextPage];
			const auto selected = Revalidate(_owner, _session->userId().bare, approved, fresh);
			if (!foreground() || _stop) { show(Stage::Done); return; }
			if (selected.empty()) { advance(0); return; }
			auto wire = QVector<MTPint>();
			for (const auto id : selected) wire.push_back(MTP_int(id));
			rpc(MTPchannels_DeleteMessages(group(), MTP_vector<MTPint>(std::move(wire))),
				[this, selected](const MTPmessages_AffectedMessages &ack) {
					const auto peer = _session->data().channel(ChannelId(Group));
					_session->api().applyAffectedMessages(peer, ack);
					read(selected, [this, selected](const Rows &v) {
						const auto absent = ConfirmAbsent(selected, v);
						auto local = QVector<MTPint>();
						for (const auto id : absent) local.push_back(MTP_int(id));
						_session->data().processMessagesDeleted(peerFromChannel(ChannelId(Group)), local);
						advance(int(absent.size()));
					});
				});
		});
	}
	void advance(int count) {
		_attempted += _pages[_nextPage++].size();
		_gone += count;
		if (_stop || _nextPage == _pages.size()) { show(Stage::Done); return; }
		show(Stage::Deleting);
		QTimer::singleShot(700, this, [this] { erasePage(); });
	}
	Ui::GenericBox *_box;
	Ui::FlatLabel *_label = nullptr;
	base::weak_ptr<Window::SessionController> _controller;
	base::weak_ptr<Main::Session> _session;
	BareId _owner;
	MTP::Sender _api;
	QTimer _timeout;
	mtpRequestId _request = 0;
	uint64 _ticket = 0, _hash = 0;
	Id _offset = 0;
	qint64 _checked = 0, _unverified = 0, _total = 0, _attempted = 0, _gone = 0;
	std::vector<Roots> _pages;
	size_t _nextPage = 0;
	bool _stop = false;
	Stage _stage = Stage::Intro;
};
} // namespace

void ShowCommentCleanup(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) { new Cleanup(box, controller); }));
}
} // namespace Pawlygram::Clips
