// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_review_box.h"

#include "pawlygram/clips_domain.h"
#include "pawlygram/clips_navigation.h"
#include "pawlygram/clips_topics.h"
#include "pawlygram/clips_session_policy.h"
#include "pawlygram/clips_journal.h"
#include "data/data_channel.h"
#include <QtWidgets/QMenu>
#include <QtCore/QRegularExpression>
#include <map>
#include "api/api_common.h"
#include "apiwrap.h"
#include "core/application.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "mtproto/sender.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"
#include "ui/boxes/confirm_box.h"
#include "ui/widgets/labels.h"
#include "window/window_session_controller.h"

#include <QtCore/QPointer>
#include <QtCore/QDateTime>
#include <QtCore/QJsonDocument>
#include <QtCore/QSignalBlocker>
#include <QtCore/QTimer>
#include <QtCore/QUuid>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListWidget>
#include <QtWidgets/QVBoxLayout>
#include <algorithm>

namespace Pawlygram::Clips {
namespace {

constexpr auto kBot = quint64(9011045578);
QString L(const char *ru, const char *en) {
	return QString::fromUtf8(Lang::Id().startsWith(u"ru") ? ru : en);
}

std::vector<ReviewCard> Verified(not_null<Window::SessionController*> c, quint64 peer, int mid, const QUrl &opened) {
	if (Core::App().passcodeLocked() || peer != PeerId(UserId(kBot)).value || mid <= 0) return {};
	const auto prefs = QJsonDocument::fromJson(c->session().settings().clipsLibrary()).object();
	if (prefs.value(QStringLiteral("v1Receipt")).toInt() <= 0 || !Policy::Fresh(
		prefs.value(QStringLiteral("v1Checked")).toInteger(),QDateTime::currentSecsSinceEpoch())) return {};
	const auto item = c->session().data().message(UserId(kBot), MsgId(mid));
	if (!CanOpenShared(item) || item->out() || item->history()->peer->id != UserId(kBot)
		|| !item->history()->peer->asUser() || !item->history()->peer->asUser()->isBot()
		|| item->from()->id != UserId(kBot)) return {};
	const auto source = ReviewSource{int64_t(kBot),int64_t(kBot),mid,
		item->Get<HistoryMessageForwarded>() != nullptr,IsServerMsgId(item->id) && item->isRegular()};
	return ParseReviewCards(source,item->originalText().text,opened);
}

bool FromBot(const MTPDmessage &m) {
	return !m.is_out() && !m.vfwd_from() && peerFromMTP(m.vpeer_id()) == UserId(kBot)
		&& (!m.vfrom_id() || peerFromMTP(*m.vfrom_id()) == UserId(kBot));
}

class Review final : public QObject {
public:
	Review(not_null<Ui::GenericBox*> box, not_null<Window::SessionController*> controller,
			quint64 peer, int mid, QUrl opened, std::vector<ReviewCard> cards)
	: QObject(box), _box(box), _controller(base::make_weak(controller))
	, _session(base::make_weak(&controller->session())), _peer(peer), _mid(mid)
	, _opened(std::move(opened)), _cards(std::move(cards)), _rules(CurrentTopicRules())
	, _api(&controller->session().mtp()) {
		const auto at = std::find_if(_cards.begin(),_cards.end(),[&](const auto &row){return row.link == _opened;});
		if (at == _cards.end()) { box->closeBox(); return; }
		_at = size_t(at-_cards.begin());
		for (const auto id : row().topics) {
			if (_rules.names().contains(id) && _chosen.size()<8 && !selected(id)) _chosen.push_back(id);
		}
		box->setWidth(st::boxWideWidth);
		box->setTitle(rpl::single(L("Модерация · №%1","Review · #%1").arg(qlonglong(row().number))));
		const auto host = box->addRow(object_ptr<Ui::RpWidget>(box));
		host->resize(host->width(),320);
		auto palette = host->palette();
		palette.setColor(QPalette::Window, st::windowBg->c);
		palette.setColor(QPalette::WindowText, st::windowFg->c);
		palette.setColor(QPalette::Base,st::windowBg->c);
		palette.setColor(QPalette::Text,st::windowFg->c);
		palette.setColor(QPalette::Highlight,st::activeButtonBg->c);
		host->setPalette(palette);
		const auto layout = new QVBoxLayout(host);
		layout->setContentsMargins(0,0,0,0);
		_label = new QLabel(host);
		_label->setWordWrap(true);
		_label->setTextFormat(Qt::PlainText);
		_search = new QLineEdit(host);
		_search->setPlaceholderText(L("Найти тему или хештег","Find a topic or hashtag"));
		_search->setAccessibleName(L("Поиск по темам","Search topics"));
		_list = new QListWidget(host);
		_list->setAccessibleName(L("Темы клипа","Clip topics"));
		layout->addWidget(_label);
		layout->addWidget(_search);
		layout->addWidget(_list,1);
		connect(_search,&QLineEdit::textChanged,this,[this]{ fill(); });
		connect(_list,&QListWidget::itemChanged,this,[this](QListWidgetItem *item){
			if (_busy || _closed) return;
			const auto id = item->data(Qt::UserRole).toUInt();
			if (!_rules.names().contains(uint16_t(id))) return;
			if (item->checkState() == Qt::Checked) {
				if (!selected(id)) {
					if (_chosen.size() >= 8) {
						const QSignalBlocker block(_list);
						item->setCheckState(Qt::Unchecked);
						return;
					}
					_chosen.push_back(uint16_t(id));
				}
			} else {
				_chosen.erase(std::remove(_chosen.begin(),_chosen.end(),uint16_t(id)),_chosen.end());
			}
			head();
		});
		fill();head();choices();
		box->boxClosing() | rpl::on_next([this] { _closed=true; },box->lifetime());
	}
private:
	const ReviewCard &row() const { return _cards[_at]; }
	bool live() const {
		return !_closed && _controller && _session && &_controller->session()==_session.get() && !Core::App().passcodeLocked();
	}
	bool selected(uint16_t id) const { return std::find(_chosen.begin(),_chosen.end(),id)!=_chosen.end(); }
	void head() {
		_label->setText(L("%1\nТемы: %2/8%3","%1\nTopics: %2/8%3")
			.arg(row().link.toDisplayString()).arg(int(_chosen.size())).arg(row().approved ? L(" · одобрено"," · approved") : QString()));
	}
	void fill() {
		const QSignalBlocker guard(_list);
		_list->clear();
		for (const auto id : _rules.search(_search->text())) {
			auto item = new QListWidgetItem(_rules.names().at(id),_list);
			item->setData(Qt::UserRole,uint(id));
			item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
			item->setCheckState(selected(id) ? Qt::Checked : Qt::Unchecked);
		}
	}
	void choices() {
		_box->clearButtons();
		_box->addButton(rpl::single(L("Одобрить","Approve")),[this]{ decide(QLatin1Char('a')); });
		_box->addButton(rpl::single(L("Отклонить","Reject")),[this]{ decide(QLatin1Char('r')); });
		_box->addButton(rpl::single(L("Пропустить","Skip")),[this]{ decide(QLatin1Char('n')); });
		_box->addButton(tr::lng_close(),[this]{ _box->closeBox(); });
	}
	void finish(QString message) {
		if (_closed) return;
		_terminal = true;
		_search->setEnabled(false);_list->setEnabled(false);
		_label->setText(std::move(message));
		_box->clearButtons();
		_box->addButton(tr::lng_close(),[this]{ _box->closeBox(); });
	}
	void next(QUrl link,int mid) {
		if (!live()) return;
		auto controller = _controller;
		_box->closeBox();
		if (controller) OpenSharedFromChat(controller.get(),{UserId(kBot),MsgId(mid)},link);
	}
	void nextBatch(bool skipped) {
		if (_at+1<_cards.size()) next(_cards[_at+1].link,_mid);
		else finish(skipped ? L("Последняя заявка пропущена.","Skipped the last submission.") : L("Решение сохранено.","Decision saved."));
	}
	void decide(QChar action) {
		if (!live() || _busy || _terminal) return;
		const auto fresh = Verified(_controller.get(),_peer,_mid,_opened);
		const auto verified = std::any_of(fresh.begin(),fresh.end(),[&](const auto &c) {
			return c.link==row().link && c.number==row().number && c.version==row().version && c.batch==row().batch;
		});
		if (!verified) { finish(L("Карточка изменилась. Откройте её заново из бота.","This card changed. Reopen it in the bot.")); return; }
		if (row().batch && action==QLatin1Char('n')) { nextBatch(true); return; }
		QStringList topics;
		if (action==QLatin1Char('a')) {
			const auto rules=CurrentTopicRules();
			for (const auto id : _chosen) if (rules.names().contains(id)) topics.push_back(QString::number(id));
			if (topics.isEmpty()) { _label->setText(L("Выберите хотя бы одну тему.","Select at least one topic.")); return; }
		}
		const auto item = _session->data().message(UserId(kBot),MsgId(_mid));
		if (!item) return;
		_busy = true;
		_search->setEnabled(false);_list->setEnabled(false);
		_box->clearButtons();
		_box->addButton(tr::lng_close(),[this]{ _box->closeBox(); });
		_label->setText(L("Ждём подтверждения от бота…","Waiting for the bot to confirm…"));
		_nonce=QUuid::createUuid().toString(QUuid::WithoutBraces).remove(QLatin1Char('-')).left(16).toLower();
		auto message=Api::MessageToSend(Api::SendAction::FromOutsideChat(item->history()));
		message.action.replyTo.messageId=item->fullId();
		message.textWithTags.text=QStringLiteral("/pg %1 %2 %3 %4 %5").arg(_nonce,QString(action))
			.arg(qlonglong(row().number)).arg(qlonglong(row().version)).arg(topics.isEmpty()?QStringLiteral("-"):topics.join(QLatin1Char(',')));
		const auto guard=QPointer<Review>(this);
		_session->api().sendMessage(std::move(message),std::nullopt,[guard](bool sent){
			if (!guard || !guard->live() || guard->_terminal) return;
			if (!sent) { guard->unknown(); return; }
			guard->poll(0,0);
		});
		QTimer::singleShot(22000,this,[this] { if (live() && !_terminal && !_received) unknown(); });
	}
	void unknown() { if (live()) NoteJournal(*_session.get(),JournalEvent::ReviewUnconfirmed); finish(L("Нет подтверждения. Проверьте /review в боте. Команда не будет отправлена повторно.",
		"No confirmation. Check /review in the bot. The command won't be resent.")); }
	void poll(int attempt,int64_t wanted) {
		static constexpr int receiptDelays[]={450,800,1400,2000,3000,4000};
		static constexpr int nextDelays[]={550,1000,2000,3000};
		const auto delay=wanted?nextDelays[attempt]:receiptDelays[attempt];
		QTimer::singleShot(delay,this,[this,attempt,wanted] {
			if(!live()||_terminal)return;
			const auto bot=_session->data().userLoaded(UserId(kBot));
			if(!bot||!bot->asUser()||!bot->asUser()->isBot()){unknown();return;}
			_api.request(MTPmessages_GetHistory(bot->input(),MTP_int(0),MTP_int(0),MTP_int(0),
				MTP_int(24),MTP_int(0),MTP_int(0),MTP_long(0))).done([this,attempt,wanted](const MTPmessages_Messages &messages){
				if(!live()||_terminal)return;
				QString receipt;
				QUrl following;
				int mid=0;
				messages.match([](const MTPDmessages_messagesNotModified &){},[&](const auto &data){
					for(const auto &raw : data.vmessages().v) {
						if(raw.type()!=mtpc_message)continue;
						const auto &m=raw.c_message();
						if(!FromBot(m))continue;
						const auto text=qs(m.vmessage());
						if(!wanted) {
							const auto prefix=QStringLiteral("PGOK:%1:").arg(_nonce);
							if(text.startsWith(prefix)){receipt=text.mid(prefix.size());break;}
						} else if(m.vid().v>_mid) {
							auto link=FirstPost(text);
							auto cards=ParseReviewCards({int64_t(kBot),int64_t(kBot),m.vid().v,false,true},text,link);
							if(cards.size()==1&&!cards[0].batch&&cards[0].number==wanted) {
								_session->data().processUsers(data.vusers());
								_session->data().processChats(data.vchats());
								_session->data().addNewMessage(raw,MessageFlags(),NewMessageType::Existing);
								following=link;mid=m.vid().v;break;
							}
						}
					}
				});
				if(mid){next(following,mid);return;}
				if(!receipt.isNull()) {
					_received=true;
					if(row().batch && receipt==QStringLiteral("saved")){NoteJournal(*_session.get(),JournalEvent::ReviewConfirmed);nextBatch(false);return;}
					bool ok=false;
					const auto number=receipt.toLongLong(&ok);
					if(!row().batch && ok && number>=0){
						NoteJournal(*_session.get(), JournalEvent::ReviewConfirmed);
						if(number>0)poll(0,number);
						else finish(L("Решение сохранено.","Decision saved."));
					} else finish(L("Бот отклонил команду. Откройте актуальную карточку.","The bot rejected the command. Open the latest card."));
					return;
				}
				if(attempt<(wanted?3:5)){poll(attempt+1,wanted);return;}
				if(wanted)finish(L("Решение сохранено. Следующая карточка в боте.","Decision saved. Check the bot for the next card."));
				else unknown();
			}).fail([this]{ if(live()&&!_terminal)unknown(); }).send();
		});
	}
	not_null<Ui::GenericBox*> _box;
	base::weak_ptr<Window::SessionController> _controller;
	base::weak_ptr<Main::Session> _session;
	quint64 _peer;
	int _mid;
	QUrl _opened;
	std::vector<ReviewCard> _cards;
	size_t _at=0;
	TopicRules _rules;
	std::vector<uint16_t> _chosen;
	MTP::Sender _api;
	QLabel *_label=nullptr;
	QLineEdit *_search=nullptr;
	QListWidget *_list=nullptr;
	QString _nonce;
	bool _busy=false,_closed=false,_terminal=false,_received=false;
};

} // namespace

bool CanReview(not_null<Window::SessionController*> c,quint64 peer,int mid,const QUrl &opened) {
	return !Verified(c,peer,mid,opened).empty();
}
void ShowReview(not_null<Window::SessionController*> c,quint64 peer,int mid,const QUrl &opened) {
	auto canonical=CanonicalPost(opened.toString());
	auto cards=Verified(c,peer,mid,canonical);
	if(cards.empty())return;
	c->show(Box([=](not_null<Ui::GenericBox*> box){ new Review(box,c,peer,mid,canonical,cards); }));
}

namespace {
struct EditorState {bool verified=false; qint64 checked=0;};
std::map<const Main::Session*,EditorState> &Editors(){static std::map<const Main::Session*,EditorState> map;return map;}
EditorState &Editor(Main::Session &session){
	auto [it,inserted]=Editors().try_emplace(&session);
	if(inserted)session.lifetime().add([p=&session]{Editors().erase(p);});
	return it->second;
}
bool AccessFresh(Main::Session &session) {
	const auto data=QJsonDocument::fromJson(session.settings().clipsLibrary()).object();
	return data.value(u"v1Receipt"_q).toInt()>0 && Policy::Fresh(data.value(u"v1Checked"_q).toInteger(),QDateTime::currentSecsSinceEpoch());
}
bool EditorReceipt(const MTPDmessage &m){
	if(!FromBot(m))return false;
	const auto text=qs(m.vmessage());
	if(text.startsWith(u"Публикация — ")&&text.contains(u"\nИндекс "))return true;
	if(text.startsWith(u"PawlyGram · редактор\n")||text==u"Заявок на проверку больше нет.")return true;
	auto cards=ParseReviewCards({int64_t(kBot),int64_t(kBot),m.vid().v,false,true},text,FirstPost(text));
	return !cards.empty();
}
bool SamePublicPost(const QString &text,const QString &clipId){
	static const QRegularExpression Id(QStringLiteral(R"(\A[0-9]{12,24}\z)"));
	const auto url=FirstPost(text);
	return Id.match(clipId).hasMatch() && url.host()==u"www.tiktok.com" && url.path().startsWith(u"/@")
		&& (url.path().contains(u"/video/")||url.path().contains(u"/photo/")) && url.fileName()==clipId;
}
class Unlist final : public QObject {
public:
	Unlist(not_null<Ui::GenericBox*> box,not_null<Window::SessionController*> c,int mid,QString id,std::function<void()> done)
	:QObject(box),_box(box),_controller(base::make_weak(c)),_session(base::make_weak(&c->session())),
	_mid(mid),_id(std::move(id)),_done(std::move(done)),_api(&c->session().mtp()){
		box->setTitle(rpl::single(L("Убрать из рекомендаций?","Unlist this clip?")));
		_label=box->addRow(object_ptr<Ui::FlatLabel>(box,L("Пост №%1 останется в канале. Бот обновит рекомендации; это не удаление сообщения из Telegram.",
			"Channel post #%1 will remain. The bot will update recommendations; the Telegram message will not be deleted.").arg(mid),st::boxLabel));
		box->addButton(rpl::single(L("Убрать клип","Unlist clip")),[this]{send();},st::attentionBoxButton);
		box->addButton(tr::lng_cancel(),[this]{_box->closeBox();});
		box->boxClosing()|rpl::on_next([this]{_closed=true;},box->lifetime());
	}
private:
	bool live() const{return !_closed&&!_terminal&&_controller&&_session&&&_controller->session()==_session.get()&&!Core::App().passcodeLocked()&&AccessFresh(*_session.get())&&Editor(*_session.get()).verified;}
	void finish(bool success,QString text){
		if(_closed||_terminal)return;
		_terminal=true;
		_label->setText(std::move(text));_box->clearButtons();_box->addButton(tr::lng_close(),[this]{_box->closeBox();});
		if(_session)NoteJournal(*_session.get(),success?JournalEvent::ReviewConfirmed:JournalEvent::ReviewUnconfirmed);
		if(success&&_done){auto cb=std::move(_done);cb();}
	}
	void fail(){finish(false,L("Нет подтверждения. Проверьте /status. Повторно ничего не отправлено.","Not confirmed. Check /status. No command was resent."));}
	void send(){
		if(_started||!live())return;
		_started=true;
		const auto channel=_session->data().channelLoaded(ChannelId(kSourceChannel));
		const auto bot=_session->data().userLoaded(UserId(kBot));
		if(!channel||!bot||!bot->isBot()){fail();return;}
		_box->clearButtons();_box->addButton(tr::lng_close(),[this]{_box->closeBox();});
		_label->setText(L("Проверяем исходный пост…","Verifying the source post…"));
		QTimer::singleShot(22000,this,[this]{if(!_closed&&!_terminal)fail();});
		// A stale cache or reused index row must never target a different clip.
		_api.request(MTPchannels_GetMessages(channel->inputChannel(),MTP_vector<MTPInputMessage>(1,MTP_inputMessageID(MTP_int(_mid)))))
			.done([this](const MTPmessages_Messages &messages){
				if(!live())return;
				bool found=false;
				messages.match([](const MTPDmessages_messagesNotModified &){},[&](const auto &data){
					if(data.vmessages().v.size()!=1)return;
					const auto &raw=data.vmessages().v[0];if(raw.type()!=mtpc_message)return;
					const auto &m=raw.c_message();found=m.vid().v==_mid&&peerFromMTP(m.vpeer_id())==ChannelId(kSourceChannel)
						&& SamePublicPost(qs(m.vmessage()),_id);
				});
				if(!found){finish(false,L("Публикация изменилась. Команда не отправлена.","Source post changed. No command was sent."));return;}
				const auto bot=_session->data().userLoaded(UserId(kBot));
				if(!bot||!bot->isBot()){fail();return;}
				_nonce=QUuid::createUuid().toString(QUuid::WithoutBraces).remove(QLatin1Char('-')).left(16).toLower();
				auto message=Api::MessageToSend(Api::SendAction::FromOutsideChat(_session->data().history(bot)));
				message.textWithTags.text=QStringLiteral("/pg %1 unlist %2 %3").arg(_nonce).arg(_mid).arg(_id);
				const auto guard=QPointer<Unlist>(this);
				_label->setText(L("Ждём ответ бота…","Waiting for the bot…"));
				_session->api().sendMessage(std::move(message),std::nullopt,[guard](bool sent){
					if(!guard||!guard->live())return;
					if(sent)guard->poll(0);else guard->fail();
				});
			}).fail([this]{if(!_closed&&!_terminal)fail();}).send();
	}
	void poll(int attempt){
		static constexpr int delays[]={450,800,1400,2000,3000,4000};
		QTimer::singleShot(delays[attempt],this,[this,attempt]{
			if(!live())return;
			const auto bot=_session->data().userLoaded(UserId(kBot));if(!bot){fail();return;}
			_api.request(MTPmessages_GetHistory(bot->input(),MTP_int(0),MTP_int(0),MTP_int(0),MTP_int(24),MTP_int(0),MTP_int(0),MTP_long(0)))
				.done([this,attempt](const MTPmessages_Messages &messages){
					if(!live())return;
					QString receipt;
					messages.match([](const MTPDmessages_messagesNotModified &){},[&](const auto &data){
						const auto prefix=QStringLiteral("PGOK:%1:").arg(_nonce);
						for(const auto &raw:data.vmessages().v){
							if(raw.type()!=mtpc_message||!FromBot(raw.c_message()))continue;
							const auto text=qs(raw.c_message().vmessage());
							if(text.startsWith(prefix)){receipt=text.mid(prefix.size());break;}
						}
					});
					if(receipt==u"unlisted"){finish(true,L("Снято с рекомендаций. Пост остался в канале.","Unlisted. The channel post remains."));return;}
					if(receipt==u"deleted"){finish(true,L("Бот подтвердил удаление публикации.","The bot confirmed that the post was removed."));return;}
					if(!receipt.isNull()||attempt>=5){fail();return;}
					poll(attempt+1);
				}).fail([this]{if(!_closed&&!_terminal)fail();}).send();
		});
	}
	not_null<Ui::GenericBox*> _box;
	base::weak_ptr<Window::SessionController> _controller;
	base::weak_ptr<Main::Session> _session;
	int _mid;QString _id,_nonce;std::function<void()> _done;
	MTP::Sender _api;Ui::FlatLabel *_label=nullptr;
	bool _closed=false,_terminal=false,_started=false;
};
class EditorProbe final : public QObject {
public:
	EditorProbe(QMenu *menu,not_null<Window::SessionController*> c,int mid,QString id,std::function<void()> done)
	:QObject(menu),_menu(menu),_controller(base::make_weak(c)),_session(base::make_weak(&c->session())),_mid(mid),_id(std::move(id)),_done(std::move(done)),_api(&c->session().mtp()){}
	void start(){
		if(!live())return;
		const auto source=_session->data().message(PeerId(ChannelId(kSourceChannel)),MsgId(_mid));
		if(!source||!source->isRegular()||!SamePublicPost(source->originalText().text,_id))return;
		auto &editor=Editor(*_session.get());
		if(editor.verified){action();return;}
		const auto bot=_session->data().userLoaded(UserId(kBot));
		const auto chat=bot?_session->data().historyLoaded(bot):nullptr;
		if(!bot||!bot->isBot()||!chat||!chat->inChatList())return;
		const auto now=QDateTime::currentMSecsSinceEpoch();
		if(now-editor.checked<3000)return;
		editor.checked=now;
		_api.request(MTPmessages_GetHistory(bot->input(),MTP_int(0),MTP_int(0),MTP_int(0),MTP_int(24),MTP_int(0),MTP_int(0),MTP_long(0)))
			.done([this](const MTPmessages_Messages &messages){
				if(!live())return;
				bool ok=false;
				messages.match([](const MTPDmessages_messagesNotModified &){},[&](const auto &data){
					for(const auto &raw:data.vmessages().v)if(raw.type()==mtpc_message&&EditorReceipt(raw.c_message())){ok=true;break;}
				});
				if(ok){Editor(*_session.get()).verified=true;action();}
			}).send();
	}
private:
	bool live()const{return _controller&&_session&&&_controller->session()==_session.get()&&!Core::App().passcodeLocked()&&AccessFresh(*_session.get());}
	void action(){
		auto action=_menu->addAction(L("Убрать из рекомендаций…","Unlist from recommendations…"));
		connect(action,&QAction::triggered,this,[this]{
			if(!live()||!Editor(*_session.get()).verified)return;
			auto c=_controller;const auto mid=_mid;const auto id=_id;auto cb=_done;
			c->show(Box([=](not_null<Ui::GenericBox*> box){if(c)new Unlist(box,c.get(),mid,id,cb);else box->closeBox();}));
		});
	}
	QMenu *_menu; base::weak_ptr<Window::SessionController> _controller;
	base::weak_ptr<Main::Session> _session;int _mid;QString _id;std::function<void()> _done;MTP::Sender _api;
};
} // namespace
void AddUnlistAction(QMenu *menu,not_null<Window::SessionController*> c,int mid,const QString &id,std::function<void()> done){
	if(menu&&mid>0)(new EditorProbe(menu,c,mid,id,std::move(done)))->start();
}

} // namespace Pawlygram::Clips


