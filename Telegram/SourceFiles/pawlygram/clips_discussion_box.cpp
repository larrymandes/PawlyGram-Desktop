// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_discussion_box.h"

#include "pawlygram/clips_discussion.h"
#include "pawlygram/clips_catalog.h"
#include "pawlygram/clips_domain.h"
#include "pawlygram/clips_preferences.h"
#include "pawlygram/clips_privacy.h"
#include "pawlygram/clips_session_policy.h"
#include "pawlygram/clips_supporter.h"
#include "apiwrap.h"
#include "boxes/delete_messages_box.h"
#include "boxes/report_messages_box.h"
#include "core/application.h"
#include "data/data_channel.h"
#include "data/data_document.h"
#include "data/data_media_types.h"
#include "data/data_messages.h"
#include "data/data_message_reaction_id.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "history/view/history_view_chat_section.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "mtproto/sender.h"
#include "ui/boxes/confirm_box.h"
#include "window/window_session_controller.h"
#include "window/window_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"

#include <QtCore/QDateTime>
#include <QtCore/QJsonDocument>
#include <QtCore/QTimer>
#include <QtWidgets/QLabel>
#include <QtWidgets/QListWidget>
#include <QtWidgets/QMenu>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QScrollBar>
#include <QtWidgets/QVBoxLayout>

namespace Pawlygram::Clips {
namespace {
using namespace Discussion;
const auto Source = peerFromChannel(ChannelId(Privacy::Source));
const auto Group = peerFromChannel(ChannelId(Privacy::Group));
QString L(const char *ru, const char *en) {
	return QString::fromUtf8(Lang::Id().startsWith(u"ru") ? ru : en);
}
Options Filters(Main::Session &session) {
	const auto &p=session.settings().clipsPreferences();
	auto o=Options{p.popularFirst,p.showVoiceComments,p.showStickerComments,session.userId().bare,{}};
	for(auto i=p.ignoredCommenters.begin();i!=p.ignoredCommenters.end();++i) {
		const auto id=i.key().toULongLong(); if(id) o.ignored.insert(id);
	}
	return o;
}
bool Allowed(Main::Session &s) {
	return !Core::App().passcodeLocked() && s.settings().clipsPreferences().showComments
		&& CatalogAllowPublicPreview(s);
}
Kind MediaKind(const MTPDmessage &m) {
	const auto media=m.vmedia();
	if (!media) return Kind::Text;
	if(media->type()!=mtpc_messageMediaDocument) return Kind::Other;
	const auto doc=media->c_messageMediaDocument().vdocument();
	if(!doc || doc->type()!=mtpc_document) return Kind::Other;
	for(const auto &a:doc->c_document().vattributes().v) {
		if(a.type()==mtpc_documentAttributeAudio && a.c_documentAttributeAudio().is_voice()) return Kind::Voice;
		if(a.type()==mtpc_documentAttributeSticker) return Kind::Sticker;
	}
	return Kind::Other;
}
std::optional<Comment> Parse(const MTPMessage &row,int root) {
	if(row.type()!=mtpc_message) return {};
	const auto &m=row.c_message();
	const auto reply=m.vreply_to();
	if(peerFromMTP(m.vpeer_id())!=Group || !reply || reply->type()!=mtpc_messageReplyHeader) return {};
	const auto &h=reply->c_messageReplyHeader();
	const auto parent=h.vreply_to_msg_id().value_or_empty(); const auto top=h.vreply_to_top_id().value_or_empty();
	if(!InThread(m.vid().v,root,parent,top,h.vreply_to_peer_id() && peerFromMTP(*h.vreply_to_peer_id())!=Group)) return {};
	auto c=Comment{m.vid().v,parent,0,m.vfrom_id()?peerFromMTP(*m.vfrom_id()).value:0,qs(m.vmessage()),MediaKind(m),bool(m.vfwd_from())};
	if(const auto r=m.vreactions()) {
		for(const auto &n:r->data().vresults().v) {
			const auto &x=n.data();
			const auto &v=x.vreaction();
			if(v.type()==mtpc_reactionEmoji) {
				const auto emoji=qs(v.c_reactionEmoji().vemoticon());
				if(emoji==u"❤" || emoji==u"❤️") c.hearts=std::max(c.hearts,x.vcount().v);
			}
		}
	}
	return c;
}
class Panel final : public QObject {
public:
	Panel(not_null<Ui::GenericBox*> box,not_null<Window::SessionController*> controller,
			not_null<HistoryItem*> post)
	: QObject(box),_box(box),_controller(base::make_weak(controller)),_session(base::make_weak(&controller->session())),
		_api(&controller->session().mtp()),_post(int(post->id.bare)),_url(FirstPost(post->originalText().text)) {
		_box->setTitle(rpl::single(L("Комментарии","Comments")));
		auto body=_box->addRow(object_ptr<Ui::RpWidget>(_box));
		body->resize(1,370);
		auto layout=new QVBoxLayout(body); layout->setContentsMargins(0,0,0,0);
		_note=new QLabel(body); _note->setWordWrap(true); _note->setTextFormat(Qt::PlainText);
		layout->addWidget(_note);
		_list=new QListWidget(body); _list->setWordWrap(true);
		_list->setAccessibleName(L("Комментарии к клипу","Clip comments"));
		_list->setContextMenuPolicy(Qt::CustomContextMenu);
		layout->addWidget(_list,1);
		_more=new QPushButton(L("Показать ещё","Show more"),body);
		layout->addWidget(_more); _more->hide();
		connect(_more,&QPushButton::clicked,this,[=,this] { if(_busy) return; if(!_root) resolve(); else fetch(_failedOffset.value_or(_next)); });
		connect(_list,&QListWidget::itemActivated,this,[=,this](QListWidgetItem *i) {
			if(i->data(Qt::UserRole+1).toBool()) {
				const auto id=i->data(Qt::UserRole).toInt();
				if(!_expanded.remove(id)) _expanded.insert(id);
				render(); return;
			}
			menu(i,_list->viewport()->mapToGlobal(_list->visualItemRect(i).center()));
		});
		connect(_list,&QListWidget::customContextMenuRequested,this,[=,this](QPoint p) {
			if(auto i=_list->itemAt(p); i && !i->data(Qt::UserRole+1).toBool()) menu(i,_list->viewport()->mapToGlobal(p));
		});
		connect(_list->verticalScrollBar(),&QScrollBar::valueChanged,this,[this] { queueLabels(); });
		_box->addButton(rpl::single(L("Написать","Compose")),[this] { native(0,false); });
		_box->addLeftButton(rpl::single(L("Обновить","Refresh")),[this] { if(!_busy) { if(_root) fetch(0); else resolve(); } });
		_box->addButton(tr::lng_close(),[=] { box->closeBox(); });
		controller->session().settings().clipsPreferencesValue() | rpl::on_next([this] {
			if(!live()) { _box->closeBox(); return; }
			_list->setAlternatingRowColors(_session->settings().clipsPreferences().glassComments);
			_list->setFrameShape(_session->settings().clipsPreferences().glassComments ? QFrame::StyledPanel : QFrame::NoFrame);
			render();
		},box->lifetime());
		box->boxClosing() | rpl::on_next([this] { _closed=true; _timer.stop(); },box->lifetime());
		WatchDiscussion(controller,box,box->lifetime(),[=,this] { _list->clear(); box->closeBox(); });
		_timer.setInterval(6000); connect(&_timer,&QTimer::timeout,this,[this]{
			if(!live()) { _box->closeBox(); return; }
			if(_root && !_busy && !_menu && !_list->verticalScrollBar()->isSliderDown()
					&& _list->verticalScrollBar()->value()==0 && !_failedOffset) fetch(0,true);
		}); _timer.start(); resolve();
	}
private:
	bool live() const { return !_closed && _controller && _session && &_controller->session()==_session.get() && Allowed(*_session.get()); }
	void failed(int offset) {
		_busy=false; _failedOffset=offset; _more->setText(L("Повторить","Retry")); _more->show();
		_note->setText(L("Не удалось проверить обсуждение. Изменений нет.","Could not verify the discussion. Nothing was changed."));
	}
	void resolve() {
		if(!live() || _busy) return;
		auto source=_session->data().peerLoaded(Source);
		if(!source || !_post || _url.isEmpty()) { failed(0); return; }
		_busy=true; _note->setText(L("Проверяем обсуждение…","Verifying discussion…"));
		_api.request(MTPmessages_GetDiscussionMessage(source->input(),MTP_int(_post))).done([this](const MTPmessages_DiscussionMessage &r) {
			_busy=false; if(!live()) return;
			const auto &d=r.data(); int candidate=0;
			for(const auto &msg:d.vmessages().v) {
				if(msg.type()!=mtpc_message) continue;
				const auto &m=msg.c_message(); const auto f=m.vfwd_from();
				if(peerFromMTP(m.vpeer_id())!=Group || !f) continue;
				const auto &h=f->data();
				if(!m.vfrom_id() || peerFromMTP(*m.vfrom_id())!=Source || !h.vfrom_id() || peerFromMTP(*h.vfrom_id())!=Source
						|| h.vchannel_post().value_or_empty()!=_post || m.vid().v<=0
						|| FirstPost(qs(m.vmessage()))!=_url || candidate) { failed(0); return; }
				candidate=m.vid().v;
			}
			if(!candidate) { failed(0); return; }
			auto &data=_session->data(); data.processUsers(d.vusers()); data.processChats(d.vchats());
			data.processMessages(d.vmessages(),NewMessageType::Existing);
			auto group=data.peerLoaded(Group); auto item=data.message(Group,candidate);
			if(!group || !group->isMegagroup() || !item || !group->computeUnavailableReason().isEmpty()) { failed(0); return; }
			_root=candidate; _automatic=Filters(*_session.get()).popular?2:0; fetch(0);
		}).fail([this] { if(live()) failed(0); }).send();
	}
	void fetch(int offset,bool ticking=false) {
		if(!live() || !_root || _busy) return;
		const auto group=_session->data().peerLoaded(Group);
		if(!group) { failed(offset); return; }
		_busy=true; _failedOffset.reset(); _more->setEnabled(false);
		_api.request(MTPmessages_GetReplies(group->input(),MTP_int(_root),MTP_int(offset),MTP_int(0),MTP_int(0),
			MTP_int(40),MTP_int(0),MTP_int(0),MTP_long(0))).done([=,this](const MTPmessages_Messages &r){
			_busy=false; _more->setEnabled(true); if(!live()) return;
			r.match([&](const MTPDmessages_messagesNotModified &) { failed(offset); },[&](const auto &d) {
				const auto &rows=d.vmessages().v;
				if(rows.size()>40) { failed(offset); return; }
				int oldest=0; QMap<int,Comment> page;
				for(const auto &m:rows) {
					const auto id=IdFromMessage(m).bare;
					if(id>_root && (!offset || id<offset)) oldest=oldest?std::min(oldest,int(id)):int(id);
					if(auto c=Parse(m,_root); c && (!offset || c->id<offset)) page.insert(c->id,*c);
				}
				if(!rows.empty() && !oldest) { failed(offset); return; }
				auto &data=_session->data(); data.processUsers(d.vusers()); data.processChats(d.vchats());
				data.processMessages(d.vmessages(),NewMessageType::Existing);
				if(!offset) {
					const bool full=rows.size()==40;
					for(auto i=_comments.begin();i!=_comments.end();) {
						if((!full || i.key()>=oldest) && !page.contains(i.key())) i=_comments.erase(i); else ++i;
					}
				}
				for(auto i=page.begin();i!=page.end();++i) {
					if(ticking && _comments.contains(i.key())) {
						// Keep ranking frozen until explicit reload/pagination so a reaction
						// never moves a row below the pointer.
						_frozen.try_emplace(i.key(),_comments.value(i.key()).hearts);
					}
					_comments.insert(i.key(),*i);
				}
				if(!ticking) _frozen.clear();
				if(!ticking || !_next) {
					if(offset || _comments.size()<=40 || rows.size()<40) _next=rows.size()==40 ? oldest : 0;
				}
				_more->setText(L("Показать ещё","Show more")); _more->setVisible(_next>0);
				render();
				if(!ticking && _next && (_automatic>0 || (_order.empty() && _comments.size()<300))) {
					if(_automatic>0) --_automatic; fetch(_next);
				}
			});
		}).fail([=,this] { if(live()) { _more->setEnabled(true); failed(offset); } }).send();
	}
	void render(){
		if(!live()) return;
		const auto pos=_list->verticalScrollBar()->value(); const auto selected=_list->currentItem()?_list->currentItem()->data(Qt::UserRole).toInt():0;
		auto sorted=_comments;
		for(const auto &[id,h]:_frozen) if(sorted.contains(id)) sorted[id].hearts=h;
		_order=Rows(sorted,Filters(*_session.get()),_expanded); _list->clear();
		for(const auto &r:_order) {
			auto item=new QListWidgetItem(_list); item->setData(Qt::UserRole,r.id);
			item->setData(Qt::UserRole+1,r.otherReplies!=0);
			if(r.otherReplies) {
				item->setText(_expanded.contains(r.id)?L("    Свернуть ответы","    Collapse replies"):L("    Ещё ответов: %1","    %1 more replies").arg(r.otherReplies)); continue;
			}
			const auto &c=_comments.constFind(r.id).value();
			const auto peer=c.author?_session->data().peerLoaded(PeerId(c.author)):nullptr;
			auto title=peer?peer->name():L("Автор","Author");
			if(HasSupporterBadge(peer)) item->setIcon(QIcon(QPixmap::fromImage(SupporterMark())));
			if(_session->settings().clipsPreferences().showRelationships) {
				const auto rel=_labels.value(c.author);
				if(rel==Relation::Friend) title+=L(" · Друг"," · Friend");
				if(rel==Relation::Known) title+=L(" · Знакомый"," · Known");
			}
			auto body=c.kind==Kind::Voice?L("🎤 Голосовое сообщение","🎤 Voice message"):c.kind==Kind::Sticker?L("Стикер","Sticker"):
				c.text.isEmpty()?L("Медиа","Media"):c.text;
			const auto prefix=r.depth?QStringLiteral("    "):QString();
			item->setText(prefix+title+(c.hearts?QStringLiteral("  ♥ %1").arg(c.hearts):QString())+QChar('\n')+prefix+body.left(4096));
			if(selected==r.id) _list->setCurrentItem(item);
		}
		_list->verticalScrollBar()->setValue(pos);
		if(_root && !_failedOffset) {
			auto text=_order.empty()?(_comments.empty()?L("Оставьте первый комментарий.","Be the first to comment."):L("Комментарии скрыты фильтрами.","Comments hidden by your filters.")):
				Filters(*_session.get()).popular?L("Сначала популярные · выберите комментарий для действий","Popular first · select a comment for actions"):
					L("Сначала новые · выберите комментарий для действий","Newest first · select a comment for actions");
			const auto group=_session->data().peerLoaded(Group);
			if(group) if(const auto wait=group->slowmodeSecondsLeft()) text+=L(" · Медленный режим: %1 с"," · Slow mode: %1 s").arg(wait);
			_note->setText(text);
		}
		queueLabels();
	}
	void queueLabels() {
		if(_labelQueued || !_root || !_list->count()) return;
		_labelQueued=true; QTimer::singleShot(0,this,[this] { _labelQueued=false; nextLabel(); });
	}
	void nextLabel() {
		if(!live() || _labelBusy || !_session->settings().clipsPreferences().showRelationships) return;
		const auto start=std::max(0,_list->indexAt(QPoint(2,2)).row());
		for(int j=start;j<std::min(start+12,_list->count());++j) {
			const auto i=_list->item(j); if(i->data(Qt::UserRole+1).toBool()) continue;
			const auto row=_comments.value(i->data(Qt::UserRole).toInt()); const auto id=row.author;
			if(!id || id==_session->userId().bare || id==GroupHelp || _checked.contains(id)) continue;
			const auto user=_session->data().peerLoaded(PeerId(id)); const auto u=user?user->asUser():nullptr;
			const auto h=u?_session->data().historyLoaded(user):nullptr;
			if(!u || u->isBot() || u->isInaccessible() || !h || !h->inChatList()) continue;
			_checked.insert(id); _labelBusy=true;
			const auto allowed=[=,this] { return live() && _session->settings().clipsPreferences().showRelationships && h->inChatList(); };
			const auto finish=[=,this](bool found,bool actual) {
				_labelBusy=false;
				if(!allowed()) return;
				_labels.insert(id,Relationship(true,true,true,found,actual)); render();
			};
			const auto evidence=[id](const MTPmessages_Messages &r) {
				bool found=false,actual=false;
				r.match([](const MTPDmessages_messagesNotModified &){},[&](const auto &d){
					for(const auto &v:d.vmessages().v) if(v.type()==mtpc_message && peerFromMTP(v.c_message().vpeer_id()).value==id) {
						actual=true; if(!FirstPost(qs(v.c_message().vmessage())).isEmpty()) found=true;
					}
				});
				return std::pair(found,actual);
			};
			_api.request(MTPmessages_Search(MTP_flags(0),u->input(),MTP_string("tiktok"),MTP_inputPeerEmpty(),MTP_inputPeerEmpty(),
				MTPVector<MTPReaction>(),MTP_int(0),MTP_inputMessagesFilterEmpty(),MTP_int(0),MTP_int(0),MTP_int(0),MTP_int(0),
				MTP_int(80),MTP_int(0),MTP_int(0),MTP_long(0))).done([=,this](const MTPmessages_Messages &r) {
				if(!allowed()) { _labelBusy=false; return; }
				if(evidence(r).first) { finish(true,true); return; }
				_api.request(MTPmessages_GetHistory(u->input(),MTP_int(0),MTP_int(0),MTP_int(0),MTP_int(80),MTP_int(0),MTP_int(0),MTP_long(0)))
				.done([=](const MTPmessages_Messages &recent){ const auto [found,actual]=evidence(recent); finish(found,actual); })
				.fail([=] { finish(false,false); }).send();
			}).fail([=] { finish(false,false); }).send();
			break;
		}
	}
	void menu(QListWidgetItem *i,QPoint where) {
		if(!live() || _menu || !i) return;
		const auto id=i->data(Qt::UserRole).toInt(); if(!_comments.contains(id)) return;
		const auto c=_comments.value(id); auto m=new QMenu(_list); _menu=m; m->setAttribute(Qt::WA_DeleteOnClose);
		connect(m,&QObject::destroyed,this,[this] { _menu=nullptr; });
		m->addAction(L("Открыть в обсуждении","Open in discussion"),this,[=,this] { native(id,false); });
		if(c.author!=GroupHelp) m->addAction(L("Поставить / убрать ♥","Toggle ♥"),this,[=,this] { heart(id); });
		if(c.author!=GroupHelp) m->addAction(L("Ответить","Reply"),this,[=,this] { native(id,true); });
		if(_labels.value(c.author)!=Relation::None && _session->settings().clipsPreferences().showRelationships)
			m->addAction(L("Почему эта метка?","Why this label?"),this,[=,this] {
				if(!live()) return;
				_controller->show(Ui::MakeInformBox((_labels.value(c.author)==Relation::Friend?
					L("В вашей личной переписке найдена ссылка на TikTok. Её могли отправить вы или собеседник.","A TikTok link was found in your private chat. Either of you may have sent it."):
					L("У вас есть личная переписка, но в проверенных сообщениях нет ссылок на TikTok.","You have a private chat, but the messages checked contain no TikTok links."))+
					L(" Эту метку видите только вы."," Only you see this label.")));
			});
		if(c.author && c.author!=GroupHelp && c.author!=_session->userId().bare) {
			m->addAction(L("Скрыть этого автора","Hide this commenter"),this,[=,this] {
				if(!live()) return;
				auto p=_session->settings().clipsPreferences();
				const auto user=_session->data().peerLoaded(PeerId(c.author));
				p.ignoredCommenters.insert(QString::number(c.author),user?user->name():QString::number(c.author));
				_session->settings().setClipsPreferences(std::move(p)); _session->saveSettingsDelayed();
			});
			m->addAction(L("Пожаловаться…","Report…"),this,[=,this] {
				if(!live() || !_comments.contains(id)) return;
				if(auto g=_session->data().peerLoaded(Group)) ShowReportMessageBox(_controller->uiShow(),g,{MsgId(id)},{});
			});
		}
		if(c.author==_session->userId().bare) m->addAction(L("Удалить свой комментарий…","Delete my comment…"),this,[=,this] {
			if(!live() || !_comments.contains(id)) return;
			if(auto msg=_session->data().message(Group,id);msg && msg->from()->id==_session->userPeerId() && msg->canDelete()
					&& InThread(id,_root,msg->replyToId().bare,msg->replyToTop().bare,false))
				_controller->show(Box<DeleteMessagesBox>(msg));
		});
		m->popup(where);
	}
	void heart(int id) {
		if(!live() || _reacting.contains(id) || !_comments.contains(id)) return;
		const auto peer=_session->data().peerLoaded(Group);
		const auto group=peer?peer->asChannel():nullptr;
		if(!group) return;
		_reacting.insert(id);
		_api.request(MTPchannels_GetMessages(group->inputChannel(),MTP_vector<MTPInputMessage>(1,MTP_inputMessageID(MTP_int(id)))))
		.done([=,this](const MTPmessages_Messages &res) {
			_reacting.remove(id); if(!live()) return;
			res.match([](const MTPDmessages_messagesNotModified &) {},[&](const auto &d) {
				if(d.vmessages().v.size()!=1) return;
				const auto &raw=d.vmessages().v.front(); const auto fresh=Parse(raw,_root);
				if(!fresh || fresh->id!=id || fresh->author==GroupHelp || !Visible(*fresh,Filters(*_session.get()))) return;
				const auto item=_session->data().message(Group,id); const auto r=raw.c_message().vreactions();
				if(!item || !item->canReact() || (r && r->data().is_min())) return;
				item->updateReactions(r);
				item->toggleReaction(Data::ReactionId{QStringLiteral("❤")},HistoryReactionSource::Quick);
				QTimer::singleShot(1000,this,[this] { if(live() && !_busy) fetch(0,true); });
			});
		}).fail([=,this] { _reacting.remove(id); }).send();
	}
	void native(int id,bool reply){
		if(!live() || !_root || (id && !_comments.contains(id))) return;
		const auto item=_session->data().message(Group,_root);
		if(!item || !item->history()->peer->computeUnavailableReason().isEmpty()) return;
		auto view=HistoryView::ChatViewId{.history=item->history(),.repliesRootId=item->id,.pawlyDiscussion=true};
		auto m=std::make_shared<HistoryView::ChatMemento>(view,MsgId(id));
		if(reply && id) m->setPawlyReplyTo(id);
		auto controller=_controller;
		_box->closeBox();
		if(controller) controller->showSection(std::move(m));
	}
	not_null<Ui::GenericBox*> _box;
	base::weak_ptr<Window::SessionController> _controller;
	base::weak_ptr<Main::Session> _session;
	MTP::Sender _api;
	int _post=0,_root=0,_next=0,_automatic=0;
	QUrl _url; QTimer _timer; QMenu *_menu=nullptr;
	QListWidget *_list=nullptr; QLabel *_note=nullptr; QPushButton *_more=nullptr;
	QMap<int,Comment> _comments; std::map<int,int> _frozen;
	std::vector<Row> _order; QSet<int> _expanded; QSet<quint64> _checked; QSet<int> _reacting;
	QMap<quint64,Relation> _labels;
	bool _closed=false,_busy=false,_labelQueued=false,_labelBusy=false;
	std::optional<int> _failedOffset;
};
} // namespace

void WatchDiscussion(not_null<Window::SessionController*> controller, QWidget *owner,
		rpl::lifetime &lifetime, Fn<void()> denied, MsgId composerRoot) {
	struct Guard {
		bool terminal = false;
		qint64 renewed = 0;
		std::unique_ptr<CatalogSession> verifier;
	};
	const auto state = std::make_shared<Guard>();
	const auto timer = new QTimer(owner);
	timer->setTimerType(Qt::PreciseTimer);
	timer->setSingleShot(true);
	const auto check = [=] {
		if (state->terminal) return;
		auto &s = controller->session();
		if (controller->window().sessionController() != controller.get() || !Allowed(s)) {
			state->terminal = true;
			timer->stop();
			denied();
			return;
		}
		const auto deadline = s.settings().clipPublicPreviewDeadline();
		const auto now = QDateTime::currentMSecsSinceEpoch();
		const auto until = deadline * 1000 - now;
		if (until <= 30000 && state->renewed != deadline) {
			state->renewed = deadline;
			if (!state->verifier) state->verifier = std::make_unique<CatalogSession>(&s);
			state->verifier->check([](bool,QString) {}); // Never renew a receipt locally.
		}
		const auto wait = std::max(qint64(1), until - (state->renewed == deadline ? 0 : 30000));
		timer->start(int(std::min(wait, qint64(180000))));
	};
	QObject::connect(timer,&QTimer::timeout,owner,check);
	controller->session().settings().clipPreviewChanges() | rpl::on_next(check,lifetime);
	controller->window().sessionControllerValue() | rpl::skip(1) | rpl::on_next(check,lifetime);
	Core::App().passcodeLockChanges() | rpl::on_next(check,lifetime);
	controller->session().settings().clipsPreferencesValue() | rpl::skip(1) | rpl::on_next(check,lifetime);
	if (composerRoot) {
		// Local temporary IDs become server IDs only after Telegram accepts the send.
		// Merely visiting, drafting, a failed send or activity in a different thread
		// must never count as a comment in the recommendations.
		controller->session().data().itemIdChanged() | rpl::on_next([=](const Data::Session::IdChange &event) {
			auto &s=controller->session();
			if(state->terminal || !Allowed(s) || !s.settings().clipsPreferences().saveHistory
					|| !s.settings().clipsPreferences().recommendations || event.newId.peer!=Group
					|| !IsClientMsgId(event.oldId) || !IsServerMsgId(event.newId.msg)) return;
			const auto item=s.data().message(event.newId); const auto root=s.data().message(Group,composerRoot);
			if(!item || !root || item->from()->id!=s.userPeerId()
					|| !InThread(int(item->id.bare),int(composerRoot.bare),int(item->replyToId().bare),int(item->replyToTop().bare),false)) return;
			const auto clip=Policy::PostId(FirstPost(root->originalText().text)).toULongLong();
			if(!clip) return;
			auto history=LoadLocalHistory(s);
			history.record(clip,QDateTime::currentSecsSinceEpoch(),[](HistoryEvent &e) { e.commented=true; });
			SaveLocalHistory(s,history);
		},lifetime);
	}
	timer->start(0);
}
void FilterDiscussionSlice(not_null<Window::SessionController*> controller, MsgId root, Data::MessagesSlice &slice) {
	auto &session=controller->session();
	if(!Allowed(session)) { slice.ids.clear(); slice.fullCount=0; return; }
	const auto options=Filters(session);
	const auto previous=slice.ids.size();
	std::erase_if(slice.ids,[&](FullMsgId id) {
		if(id.peer!=Group) return true;
		if(id.msg==root) return false;
		const auto item=session.data().message(id);
		if(!item) return true;
		const auto media=item->media(); const auto doc=media?media->document():nullptr;
		return !Visible({int(id.msg.bare),0,0,item->from()->id.value,item->originalText().text,
			doc&&doc->voice()?Kind::Voice:doc&&doc->sticker()?Kind::Sticker:Kind::Text,
			item->Has<HistoryMessageForwarded>()},options);
	});
	if(slice.ids.size()!=previous) {
		slice.fullCount.reset();
		if(std::find(slice.ids.begin(),slice.ids.end(),slice.nearestToAround)==slice.ids.end())
			slice.nearestToAround=slice.ids.empty()?FullMsgId():slice.ids.front();
	}
}
void OpenDiscussion(not_null<Window::SessionController*> controller,not_null<HistoryItem*> post) {
	if(!IsServerMsgId(post->id) || !Allowed(controller->session()) || &post->history()->session()!=&controller->session()
			|| post->history()->peer->id!=Source || !post->repliesAreComments()) return;
	controller->show(Box([=](not_null<Ui::GenericBox*> box) { new Panel(box,controller,post); }));
}
} // namespace Pawlygram::Clips
