// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_session.h"
#include "pawlygram/clips_rank.h"
#include "pawlygram/clips_watch_history.h"
#include <chrono>
#include <cmath>
#include "pawlygram/clips_telegram.h"
#include "pawlygram/clips_session_policy.h"
#include "pawlygram/clips_journal.h"
#include "pawlygram/clips_catalog.h"
#include "pawlygram/clips_cache_account.h"
#include "pawlygram/clips_chat_covers.h"
#include "pawlygram/clips_domain.h"
#include "pawlygram/clips_discussion_box.h"

#include "apiwrap.h"
#include "main/main_app_config.h"
#include "data/data_channel.h"
#include "data/data_changes.h"
#include "data/data_drafts.h"
#include "data/data_message_reaction_id.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "lang/lang_instance.h"
#include "main/main_session.h"
#include "main/main_session_settings.h"
#include "mainwidget.h"
#include "mtproto/sender.h"
#include "window/window_peer_menu.h"
#include "window/window_session_controller.h"
#include "window/window_session_controller_link_info.h"

#include <QtCore/QDateTime>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtCore/QSet>
#include <algorithm>
#include <climits>
#include <random>

namespace Pawlygram::Clips {
namespace {
rpl::event_stream<Main::Session*> &AccessRevoked() {
	static rpl::event_stream<Main::Session*> events;
	return events;
}
using Policy::PostId;
constexpr auto kAccessSeconds = Policy::AccessSeconds;
constexpr auto kHistoryPage = 32;
constexpr auto kFriendsPage = 50;
QString Local(const char *en, const char *ru) {
	return QString::fromUtf8(Lang::GetInstance().id().startsWith(u"ru") ? ru : en);
}
QString Identity(const QUrl &url) {
	const auto id = PostId(url);
	return id.isEmpty() ? url.toString() : id;
}
QString ShareKey(quint64 peer, int msg) {
	return QString::number(peer) + QChar(':') + QString::number(msg);
}
QJsonObject Encode(const FeedEntry &e) {
	return {{u"url"_q, e.post.toString()}, {u"p"_q, QString::number(e.peer)},
		{u"m"_q, e.message}, {u"c"_q, e.channelPost}, {u"local"_q, e.localOnly}};
}
FeedEntry Decode(const QJsonValue &value) {
	const auto obj = value.toObject();
	auto e = FeedEntry();
	e.post = CanonicalPost(obj.value(u"url"_q).toString());
	e.peer = obj.value(u"p"_q).toString().toULongLong();
	e.message = obj.value(u"m"_q).toInt();
	e.channelPost = obj.value(u"c"_q).toInt();
	e.localOnly = obj.value(u"local"_q).toBool();
	e.key = e.peer && e.message > 0 ? ShareKey(e.peer,e.message) : Identity(e.post);
	return e;
}
struct Batch {
	QList<HistoryItem*> rows;
	QMap<QString,bool> hearts;
	QSet<QString> repeated;
	QMap<QString,int> replies;
	int rate = 0;
	int count = 0;
};
Batch Accept(Main::Session &session, const MTPmessages_Messages &result) {
	auto batch = Batch();
	result.match([](const MTPDmessages_messagesNotModified &) {}, [&](const auto &data) {
		session.data().processUsers(data.vusers());
		session.data().processChats(data.vchats());
		if constexpr (requires { data.vnext_rate(); }) {
			batch.rate = data.vnext_rate().value_or_empty();
		}
		batch.count = data.vmessages().v.size();
		QSet<QString> rawIds;
		for (const auto &message : data.vmessages().v) {
			if (message.type() != mtpc_message) continue;
			const auto &source = message.c_message();
			const auto key = ShareKey(peerFromMTP(source.vpeer_id()).value,source.vid().v);
			if (rawIds.contains(key)) batch.repeated.insert(key);
			rawIds.insert(key);
			if (const auto item = session.data().addNewMessage(message,
					MessageFlags(), NewMessageType::Existing)) {
				// TDesktop may return an old HistoryItem for Existing, even when
				// the peer and message ID are the same after a remote edit.
				const auto &raw = message.c_message();
				if (item->history()->peer->id != peerFromMTP(raw.vpeer_id())
					|| item->id != raw.vid().v || item->originalText().text != qs(raw.vmessage())) continue;
				if (const auto replies=raw.vreplies();replies && item->history()->peer->id == PeerId(ChannelId(kSourceChannel))
						&& replies->data().is_comments() && replies->data().vchannel_id()) {
					batch.replies.insert(key,std::max(0,replies->data().vreplies().v));
				}
				const auto reactions = raw.vreactions();
				if (!reactions || !reactions->data().is_min()) {
					bool mine = false;
					if (reactions) for (const auto &count : reactions->data().vresults().v) {
						const auto &r = count.data();
						if (r.vchosen_order()) {
							const auto emoji = Data::ReactionFromMTP(r.vreaction()).emoji();
							if (emoji == u"❤" || emoji == u"❤️") mine = true;
						}
					}
					batch.hearts.insert(ShareKey(item->history()->peer->id.value, raw.vid().v),mine);
				}
				batch.rows.push_back(item);
			}
		}
	});
	return batch;
}
const auto Heart = Data::ReactionId{ QString::fromUtf8("❤") };
bool IsHeart(const Data::ReactionId &r) {
	return r.emoji() == u"❤" || r.emoji() == u"❤️";
}
bool HasHeart(HistoryItem *item) {
	return item && std::ranges::any_of(item->chosenReactions(), IsHeart);
}
} // namespace

struct FeedSession::Impl final : QObject {
	explicit Impl(not_null<Window::SessionController*> c)
	: controller(c), session(c->session()), catalog(&session), api(std::make_unique<MTP::Sender>(&session.mtp())) {
		AccessRevoked().events() | rpl::on_next([this](Main::Session *account) {
			if (account != &session) return;
			api = std::make_unique<MTP::Sender>(&session.mtp());
			catalog.reset();
			expiry.stop();
			lock(true,Local("Access was cleared on this device.","Подтверждение на этом устройстве удалено."));
		},lifetime);
		expiry.setSingleShot(true);
		connect(&expiry, &QTimer::timeout, this, [this] {
			start(tab, callback);
		});
		control.setInterval(45000);
		connect(&control, &QTimer::timeout, this, [this] {
			const auto token = gen;
			if (!gate || checkingControl) return;
			// A paused machine may wake after the lease expired. Invalidate
			// media and check the account afresh before any more work.
			if (!permitted()) { start(tab,callback); return; }
			checkingControl = true;
			catalog.check([this, token](bool ok, QString why) {
				if (token != gen) return;
				checkingControl = false;
				if (!ok || !renewLease()) lock(false, why);
				else notify();
			});
		});
	}
	not_null<Window::SessionController*> controller;
	Main::Session &session;
	CatalogSession catalog;
	std::unique_ptr<MTP::Sender> api;
	rpl::lifetime lifetime;
	QSet<int> withdrawn;
	QTimer expiry, control;
	FeedTab tab = FeedTab::ForYou;
	FeedSnapshot snapshot;
	std::function<void(const FeedSnapshot&)> callback;
	int gen = 0, rate = 0, cursor = 0;
	PeerId cursorPeer;
	ChannelData *source = nullptr;
	bool gate = false, checkingControl = false;
	bool loadingLikes = false, checkingAccess = false;
	std::optional<FeedEntry> anchor;
	std::optional<RankScope> scope;
	int earliest = 0, latest = 0, pageBudget = 4;
	qsizetype beforePage = 0;
	bool anchorLoaded = false;
	Viewing viewing;
	quint64 lastDisplay = 0;
	QString recentKey; int recentTicks=0; double lastTick=0.;
	QSet<QString> keys;
	QSet<QString> discussionProbed;
	QHash<QString,int> counts;

	QJsonObject library() const {
		return QJsonDocument::fromJson(session.settings().clipsLibrary()).object();
	}
	void save(QJsonObject obj) {
		session.settings().setClipsLibrary(QJsonDocument(obj).toJson(QJsonDocument::Compact));
		session.saveSettingsDelayed();
	}
	bool fresh() const {
		const auto data = library();
		return data.value(u"v1Receipt"_q).toInt() > 0 && Policy::Fresh(
			data.value(u"v1Checked"_q).toInteger(), QDateTime::currentSecsSinceEpoch());
	}
	// The account's hot gate includes both the bot's 24h receipt and the
	// independent 180s index grace. A second window can invalidate it.
	bool permitted() const { return gate && CatalogAllowPublicPreview(session)
		&& snapshot.accessUntil > QDateTime::currentSecsSinceEpoch(); }
	bool renewLease() {
		const auto now = QDateTime::currentMSecsSinceEpoch();
		const auto policy = DecodePreviewGate(library());
		if (!policy.fresh(now / 1000)) return false;
		const auto until = std::min(policy.access + kAccessSeconds,policy.control + 180);
		snapshot.accessUntil = until;
		expiry.start(int(std::max<qint64>(1,until * 1000 - now)));
		SetCacheAccess(session,until);
		return true;
	}
	void notify() {
		if (callback) {
			auto fn = callback;
			auto copy = snapshot;
			fn(copy);
		}
	}
	void status(QString text) {
		snapshot.status = std::move(text);
		snapshot.loading = false;
		notify();
	}
	void lock(bool need, QString text) {
		SetCacheAccess(session,0);
		CancelChatCovers(session);
		++gen;
		control.stop();
		expiry.stop();
		gate = false;
		viewing = {};
		checkingAccess = false;
		keys.clear(); counts.clear(); discussionProbed.clear(); intents.clear(); confirmed.clear(); reactionSequence.clear();
		snapshot = {};
		snapshot.needsConsent = need;
		status(std::move(text));
	}
	void fail() {
		status(Local("Telegram didn't return this page. Try again.",
			"Не удалось загрузить страницу из Telegram. Попробуйте ещё раз."));
	}
	void denied() {
		NoteJournal(session,JournalEvent::ConsentDenied);
		auto lib = library();
		lib.remove(u"v1Receipt"_q);
		lib.remove(u"v1Checked"_q);
		save(std::move(lib));
		lock(true, Local("Open the Clips rules in the PawlyGram bot, then check access.",
			"Откройте правила клипов в боте PawlyGram, затем проверьте доступ."));
	}
	void confirm(int token, PeerData *bot, int mid) {
		if (mid <= 0) { denied(); return; }
		api->request(MTPmessages_GetBotCallbackAnswer(
			MTP_flags(MTPmessages_GetBotCallbackAnswer::Flag::f_data),
			bot->input(), MTP_int(mid), MTP_bytes(QByteArray("fb:access:1")),
			MTP_inputCheckPasswordEmpty()
		)).done([=, this](const MTPmessages_BotCallbackAnswer &value) {
			if (token != gen) return;
			const auto &ans = value.data();
			if (!ans.vmessage() || qs(*ans.vmessage()) != Policy::Receipt) {
				denied(); return;
			}
			auto lib = library();
			lib.insert(u"v1Checked"_q, QDateTime::currentSecsSinceEpoch());
			lib.insert(u"v1Receipt"_q, mid);
			save(std::move(lib));
			NoteJournal(session,JournalEvent::ConsentConfirmed);
			checkCatalog(token);
		}).fail([=, this] { if (token == gen) denied(); }).send();
	}
	void verify(int token) {
		checkingAccess = true;
		QTimer::singleShot(12000, this, [this, token] {
			if (token == gen && checkingAccess) denied();
		});
		ResolvePinned(session, *api, u"pawlygrambot"_q, UserId(Policy::ConsentBot),
			[=, this](PeerData *bot) {
			if (token != gen) return;
			if (!bot || !bot->asUser() || !bot->asUser()->isBot()) { denied(); return; }
			const auto cached = library().value(u"v1Receipt"_q).toInt();
			if (cached > 0) { confirm(token, bot, cached); return; }
			api->request(MTPmessages_GetHistory(bot->input(), MTP_int(0), MTP_int(0),
				MTP_int(0), MTP_int(12), MTP_int(0), MTP_int(0), MTP_long(0))
			).done([=, this](const MTPmessages_Messages &history) {
				if (token != gen) return;
				int match = 0;
				history.match([](const MTPDmessages_messagesNotModified &) {}, [&](const auto &data) {
					for (const auto &msg : data.vmessages().v) {
						if (msg.type() != mtpc_message) continue;
						const auto &m = msg.c_message();
						const auto author = m.vfrom_id() ? peerFromMTP(*m.vfrom_id()).value : 0;
						if (Policy::ReceiptMatches(peerFromMTP(m.vpeer_id()).value, author,
								m.is_out(), bool(m.vfwd_from()), qs(m.vmessage()))) {
							match = m.vid().v; break;
						}
					}
				});
				confirm(token, bot, match);
			}).fail([=, this] { if (token == gen) denied(); }).send();
		});
	}
	void checkCatalog(int token) {
		checkingAccess = false;
		if (!fresh()) { denied(); return; }
		catalog.check([this, token](bool ok, QString why) {
			if (token != gen) return;
			if (!ok || !renewLease()) {
				lock(false, why.isEmpty() ? Local("Clips is temporarily unavailable.",
					"Клипы временно недоступны.") : why);
				return;
			}
			gate = true;
			snapshot.permitted = true;
			control.start();
			snapshot.loading = false;
			next();
		});
	}
	void start(FeedTab which, std::function<void(const FeedSnapshot&)> fn) {
		flushViewing();
		++gen;
		catalog.reset();
		if (scope) catalog.setScope(scope);
		lastDisplay = 0; recentKey.clear(); recentTicks=0;
		tab = which;
		callback = std::move(fn);
		snapshot = {};
		snapshot.loading = true;
		snapshot.hasMore = true;
		control.stop();
		expiry.stop();
		gate = checkingControl = checkingAccess = false;
		anchorLoaded = false;
		earliest = latest = anchor ? anchor->message : 0;
		cursor = rate = 0;
		cursorPeer = {};
		loadingLikes = (tab == FeedTab::Liked);
		pageBudget = tab == FeedTab::ForYou ? 10 : 4;
		keys.clear(); counts.clear(); discussionProbed.clear(); intents.clear(); confirmed.clear(); reactionSequence.clear();
		const auto token = gen;
		const auto guard = QPointer<Impl>(this);
		notify();
		if (!guard || token != gen) return;
		if (fresh()) checkCatalog(token);
		else verify(token);
	}
	void rememberCount(HistoryItem *item,const Batch &batch) {
		const auto key=ShareKey(item->history()->peer->id.value,int(item->id.bare));
		if (item->history()->peer->id!=PeerId(ChannelId(kSourceChannel)) || batch.repeated.contains(key)) return;
		const auto id=Identity(FirstPost(item->originalText().text));
		if (!id.isEmpty() && batch.replies.contains(key)) counts[id]=batch.replies.value(key);
	}
	FeedEntry make(HistoryItem *item, const QUrl &link, bool channel) const {
		auto e = FeedEntry();
		e.peer = item->history()->peer->id.value;
		e.message = int(item->id.bare);
		e.key = ShareKey(e.peer, e.message);
		e.channelPost = channel ? e.message : 0;
		e.post = link;
		e.sender = item->from()->name(); e.senderPeer=item->from()->id.value;e.sentAt=item->date();
		e.note = channel || !session.settings().clipsPreferences().showShareNotes
			? QString() : ShareNote(item->originalText().text);
		return e;
	}
	void add(FeedEntry e) {
		if (e.channelPost && withdrawn.contains(e.channelPost) && tab == FeedTab::ForYou) return;
		const auto key = tab == FeedTab::Liked ? Identity(e.post) : e.key;
		if (e.post.isEmpty() || keys.contains(key)) return;
		keys.insert(key);
		snapshot.entries.push_back(std::move(e));
	}
	void ready() {
		if (!anchor && permitted() && snapshot.hasMore && beforePage == snapshot.entries.size() && pageBudget > 1) {
			--pageBudget;
			const auto token = gen;
			QTimer::singleShot(0,this,[this,token] {
				if (token == gen && permitted()) { snapshot.loading=false; next(); }
			});
			return;
		}
		status(snapshot.entries.isEmpty() && !snapshot.hasMore
			? Local("No clips match this feed.", "В этой ленте пока нет подходящих клипов.")
			: QString());
	}
	void withSource(int token, std::function<void(ChannelData*)> done) {
		if (source) { done(source); return; }
		ResolvePinned(session, *api, u"pawlygramvideos"_q, ChannelId(kSourceChannel),
			[=, this](PeerData *p) {
			if (token != gen || !permitted()) return;
			source = p ? p->asChannel() : nullptr;
			done(source);
		});
	}
	void next() {
		if (!permitted() || snapshot.loading || !snapshot.hasMore) return;
		snapshot.loading = true;
		beforePage = snapshot.entries.size();
		snapshot.status = {};
		const auto token = gen;
		const QPointer<Impl> guard(this);
		notify();
		if (!guard || token != gen) return;
		if (anchor) {
			if (!anchor->peer && !anchor->message) {
				add(*anchor); snapshot.focusKey=anchor->key; snapshot.hasMore=false; ready();
			} else chatWindow(token, anchorLoaded ? 1 : 0);
			return;
		}
		if (tab == FeedTab::Friends) { friends(token); return; }
		if (loadingLikes) {
			loadingLikes = false;
			for (const auto &v : library().value(u"likes"_q).toArray()) {
				auto e=Decode(v);
				if(auto item=original(e)){e.sender=item->from()->name();e.senderPeer=item->from()->id.value;e.sentAt=item->date();}
				add(std::move(e));
			}
		}
		withSource(token, [this, token](ChannelData *channel) {
			if (!channel) { fail(); return; }
			const auto &prefs = session.settings().clipsPreferences();
			if (tab == FeedTab::Liked || (!scope && (!prefs.recommendations || prefs.shuffle))) {
				channelHistory(token,channel); return;
			}
			catalog.next([=, this](QList<QPair<int,QString>> ids, bool hasMore, QString error) {
				if (token != gen || !permitted()) return;
				snapshot.hasMore = hasMore;
				if (!error.isEmpty()) { status(std::move(error)); return; }
				if (ids.isEmpty()) { ready(); return; }
				auto inputs = QVector<MTPInputMessage>();
				for (const auto &[mid, id] : ids) if (mid > 0) inputs.push_back(MTP_inputMessageID(MTP_int(mid)));
				api->request(MTPchannels_GetMessages(channel->inputChannel(),
					MTP_vector<MTPInputMessage>(std::move(inputs)))
				).done([=, this](const MTPmessages_Messages &result) {
					if (token != gen || !permitted()) return;
					const auto batch = Accept(session, result);
					const auto likes = !scope ? bookmarkIdentities() : QSet<QString>{};
					for (const auto &[mid, id] : ids) {
						for (const auto item : batch.rows) {
							if (item->history()->peer != channel || item->id != mid) continue;
							const auto link = FirstPost(item->originalText().text);
							const auto key = ShareKey(channel->id.value,mid);
							if (id.isEmpty() || PostId(link) != id || batch.repeated.contains(key)
								|| (!scope && (batch.hearts.value(key) || likes.contains(id)))
								|| item->originalText().text.trimmed() != link.toString(QUrl::FullyEncoded)) continue;
							rememberCount(item,batch);
							add(make(item, link, true));
							break;
						}
					}
					ready();
				}).fail([=, this] { if (token == gen) fail(); }).send();
			});
		});
	}
	void chatWindow(int token, int direction) {
		const auto p = session.data().peerLoaded(PeerId(anchor->peer));
		if (!p || anchor->message <= 0) { snapshot.hasMore = false; ready(); return; }
		const auto center = direction < 0 ? earliest : direction > 0 ? latest : anchor->message;
		if (!direction) {
			auto item = original(*anchor);
			if (!item) {
				snapshot.hasMore = false;
				status(Local("The original clip message is unavailable.", "Исходное сообщение с клипом недоступно."));
				return;
			}
			add(make(item, anchor->post, p->id == PeerId(ChannelId(kSourceChannel))));
			snapshot.focusKey = anchor->key;
			if (!session.settings().clipsPreferences().chatSequence) {
				anchorLoaded = true; snapshot.hasMore = false; ready(); return;
			}
		}
		const auto shift = direction < 0 ? 0 : direction > 0 ? -50 : -25;
		auto process = [=, this](const MTPmessages_Messages &res, bool search) {
			if (token != gen || !permitted() || !anchor) return;
			const auto batch = Accept(session, res);
			auto old = earliest, recent = latest;
			for (auto item : batch.rows) {
				if (item->history()->peer != p || item->id <= 0 || item->id.bare > INT_MAX) continue;
				const auto mid = int(item->id.bare);
				if ((direction < 0 && mid >= center) || (direction > 0 && mid <= center)) continue;
				// Only the indexed search advances its cursors. A recent,
				// sparse history supplement must not skip the unsearched gap.
				if (search) { earliest = std::min(mid, earliest); latest = std::max(mid, latest); }
				const auto &txt = item->originalText().text;
				if (txt.startsWith(u"Заявки PawlyGram · №")) continue;
				add(make(item, FirstPost(txt), p->id == PeerId(ChannelId(kSourceChannel))));
			}
			std::sort(snapshot.entries.begin(), snapshot.entries.end(),
				[](const FeedEntry &a,const FeedEntry &b) { return a.message < b.message; });
			if (!search) { notify(); return; }
			anchorLoaded = true;
			if (direction <= 0) snapshot.hasBefore = earliest < old;
			if (direction >= 0) snapshot.hasMore = latest > recent;
			ready();
		};
		if (!direction) {
			api->request(MTPmessages_GetHistory(p->input(), MTP_int(center), MTP_int(0),
				MTP_int(-25), MTP_int(50), MTP_int(0), MTP_int(0), MTP_long(0))
			).done([=](const MTPmessages_Messages &res) { process(res, false); }).send();
		}
		api->request(MTPmessages_Search(MTP_flags(0), p->input(), MTP_string(u"tiktok"_q),
			MTP_inputPeerEmpty(), MTP_inputPeerEmpty(), MTPVector<MTPReaction>(),
			MTP_int(0), MTP_inputMessagesFilterEmpty(), MTP_int(0), MTP_int(0), MTP_int(center),
			MTP_int(shift), MTP_int(50), MTP_int(0), MTP_int(0), MTP_long(0))
		).done([=](const MTPmessages_Messages &res) { process(res, true); })
		.fail([=, this] { if (token == gen) fail(); }).send();
	}
	void channelHistory(int token, ChannelData *channel) {
		api->request(MTPmessages_GetHistory(channel->input(), MTP_int(cursor), MTP_int(0),
			MTP_int(0), MTP_int(kHistoryPage), MTP_int(0), MTP_int(0), MTP_long(0))
		).done([=, this](const MTPmessages_Messages &result) {
			if (token != gen || !permitted()) return;
			const auto batch = Accept(session, result);
			const auto old = cursor;
			auto accepted = QList<FeedEntry>();
			const auto mix = tab != FeedTab::Liked && session.settings().clipsPreferences().shuffle;
			const auto likes = mix ? bookmarkIdentities() : QSet<QString>{};
			for (const auto item : batch.rows) {
				if (item->history()->peer != channel || item->id <= 0 || item->id.bare > INT_MAX) continue;
				cursor = cursor == 0 ? int(item->id.bare) : std::min(cursor, int(item->id.bare));
				rememberCount(item,batch);
				const auto key = ShareKey(channel->id.value,int(item->id.bare));
				if (!intents.contains(key) && batch.hearts.contains(key)) confirmed[key] = batch.hearts.value(key);
				const auto link = FirstPost(item->originalText().text);
				if (tab == FeedTab::Liked) {
					if (confirmed.value(key)) accepted.push_back(make(item,link,true));
				} else {
					const auto tid = PostId(link).toULongLong();
					if (!tid || batch.repeated.contains(key) || (mix && (confirmed.value(key) || likes.contains(Identity(link))))
						|| item->originalText().text.trimmed() != link.toString(QUrl::FullyEncoded)
						|| !catalog.eligible(int(item->id.bare),tid,mix)) continue;
					accepted.push_back(make(item,link,true));
				}
			}
			if (tab != FeedTab::Liked && session.settings().clipsPreferences().shuffle) {
				auto rng = std::mt19937(std::random_device{}());
				std::shuffle(accepted.begin(),accepted.end(),rng);
			}
			for (auto &entry : accepted) add(std::move(entry));
			if (tab == FeedTab::Liked) NoteJournal(session,JournalEvent::LikedPage,int(accepted.size()));
			snapshot.hasMore = batch.count >= kHistoryPage && cursor != old;
			ready();
		}).fail([=, this] { if (token == gen) fail(); }).send();
	}
	void friends(int token) {
		const auto &f = session.settings().clipsPreferences();
		const auto narrow = !f.groupClips && !f.channelClips && f.selectedChats.empty();
		if (f.selectedChats.empty() && (f.selectedOnly
			|| !(f.privateClips || f.groupClips || f.botClips || f.channelClips))) {
			snapshot.hasMore = false; ready(); return;
		}
		const auto since = f.friendDays
			? int(QDateTime::currentSecsSinceEpoch() - qint64(f.friendDays) * 86400) : 0;
		using Flag = MTPmessages_SearchGlobal::Flag;
		const auto offsetPeer = cursorPeer ? session.data().peerLoaded(cursorPeer) : nullptr;
		api->request(MTPmessages_SearchGlobal(MTP_flags(narrow ? Flag::f_users_only : Flag()),
			MTP_int(0), MTPInputChannel(), MTP_string(u"tiktok"_q), MTP_inputMessagesFilterEmpty(),
			MTP_int(since), MTP_int(0), MTP_int(rate), offsetPeer ? offsetPeer->input() : MTP_inputPeerEmpty(),
			MTP_int(cursor), MTP_int(kFriendsPage))
		).done([=, this](const MTPmessages_Messages &result) {
			if (token != gen || !permitted()) return;
			const auto batch = Accept(session, result);
			const auto oldPeer = cursorPeer;
			const auto oldId = cursor;
			const auto oldRate = rate;
			const auto &p = session.settings().clipsPreferences();
			QSet<QString> seen;
			if (!p.includeSeen) {
				for (const auto &v : library().value(u"seen"_q).toArray()) seen.insert(v.toString());
			}
			for (const auto item : batch.rows) {
				if (item->id <= 0 || item->id.bare > INT_MAX) continue;
				const auto peer = item->history()->peer;
				cursor = int(item->id.bare);
				cursorPeer = peer->id;
				const auto user = peer->asUser();
				const auto kind = user
					? (user->isBot() ? Policy::ChatKind::Bot : Policy::ChatKind::Person)
					: (peer->isBroadcast() ? Policy::ChatKind::Broadcast : Policy::ChatKind::Group);
				if (item->date() < since || !Policy::AcceptShare(p, peer->id.value, item->from()->id.value,
						kind, peer->isSelf(), user && user->isInaccessible())) continue;
				const auto &text = item->originalText().text;
				if (text.startsWith(u"Заявки PawlyGram · №")) continue;
				if (!seen.contains(ShareKey(cursorPeer.value, cursor)))
					add(make(item, FirstPost(text), false));
			}
			NoteJournal(session,JournalEvent::FriendPage,int(snapshot.entries.size()-beforePage));
			rate = batch.rate;
			snapshot.hasMore = batch.count > 0 && (cursor != oldId || cursorPeer != oldPeer || rate != oldRate)
				&& (batch.count >= kFriendsPage || rate != 0);
			ready();
		}).fail([=, this] { if (token == gen) fail(); }).send();
	}
	void locate(const FeedEntry &e, std::function<void(HistoryItem*)> done) {
		const auto token = gen;
		withSource(token, [this, token, e, done](ChannelData *channel) {
			if (!channel) { done(nullptr); return; }
			const auto seek = [=, this] {
				const auto numeric = PostId(e.post);
				const auto term = numeric.isEmpty() ? e.post.fileName() : numeric;
				if (term.isEmpty()) { done(nullptr); return; }
				api->request(MTPmessages_Search(MTP_flags(0), channel->input(),
					MTP_string(term), MTP_inputPeerEmpty(), MTP_inputPeerEmpty(),
					MTPVector<MTPReaction>(), MTP_int(0), MTP_inputMessagesFilterEmpty(),
					MTP_int(0), MTP_int(0), MTP_int(0), MTP_int(0),
					MTP_int(16), MTP_int(0), MTP_int(0), MTP_long(0))
				).done([=, this](const MTPmessages_Messages &res) {
					if (token != gen || !permitted()) return;
					const auto fresh = Accept(session,res);
					for (auto item : fresh.rows) {
						if (item->history()->peer == channel && Identity(FirstPost(item->originalText().text)) == Identity(e.post)) {
							rememberCount(item,fresh); done(item); return;
						}
					}
					done(nullptr);
				}).fail([=, this] { if (token == gen) done(nullptr); }).send();
			};
			if (e.channelPost <= 0) { seek(); return; }
			api->request(MTPchannels_GetMessages(channel->inputChannel(),
				MTP_vector<MTPInputMessage>(1, MTP_inputMessageID(MTP_int(e.channelPost))))
			).done([=, this](const MTPmessages_Messages &res) {
				if (token != gen || !permitted()) return;
				const auto fresh = Accept(session,res);
					for (auto item : fresh.rows) {
					if (item->history()->peer == channel && item->id == e.channelPost
						&& Identity(FirstPost(item->originalText().text)) == Identity(e.post)) {
						rememberCount(item,fresh); done(item); return;
					}
				}
				seek();
			}).fail([=, this] { if (token == gen) done(nullptr); }).send();
		});
	}
	HistoryItem *original(const FeedEntry &e) const {
		if (!e.peer || e.message <= 0) return nullptr;
		const auto item = session.data().message(FullMsgId(PeerId(e.peer), e.message));
		if (!item || Identity(FirstPost(item->originalText().text)) != Identity(e.post)) return nullptr;
		return item;
	}
	QSet<QString> bookmarkIdentities() const {
		QSet<QString> result;
		for (const auto &v : library().value(u"likes"_q).toArray()) {
			const auto id = Identity(Decode(v).post);
			if (!id.isEmpty()) result.insert(id);
		}
		return result;
	}
	bool bookmarked(const FeedEntry &e) const {
		const auto id = Identity(e.post);
		for (const auto &v : library().value(u"likes"_q).toArray()) {
			if (Identity(Decode(v).post) == id) return true;
		}
		return false;
	}
	bool liked(const FeedEntry &e) const {
		const auto share = e.peer != PeerId(ChannelId(kSourceChannel)).value;
		if (share && (e.localOnly || !session.settings().clipsPreferences().reactToShares || tab == FeedTab::Liked))
			return bookmarked(e);
		const auto t = intents.constFind(e.key);
		if (t != intents.cend()) return t->on;
		const auto known = confirmed.constFind(e.key);
		if (known != confirmed.cend()) return known.value();
		if (const auto raw = original(e)) return HasHeart(raw);
		return bookmarked(e);
	}
	struct Intent {
		FeedEntry entry;
		bool on = false;
		bool busy = false;
		quint64 version = 0;
		quint64 learnId = 0;
	};
	QHash<QString, Intent> intents;
	QHash<QString, bool> confirmed;
	struct State {
		QList<Data::ReactionId> chosen;
		bool heart = false;
	};
	void readHeart(const FeedEntry &e, std::function<void(std::optional<State>)> done) {
		const auto peer = e.peer ? session.data().peerLoaded(PeerId(e.peer)) : nullptr;
		if (!peer || e.message <= 0) { done(std::nullopt); return; }
		const auto inputs = MTP_vector<MTPInputMessage>(1,MTP_inputMessageID(MTP_int(e.message)));
		const auto read = [=](const MTPmessages_Messages &res) {
			std::optional<State> value;
			res.match([](const MTPDmessages_messagesNotModified &) {}, [&](const auto &data) {
				for (const auto &message : data.vmessages().v) {
					if (message.type() != mtpc_message) continue;
					const auto &m = message.c_message();
					if (peerFromMTP(m.vpeer_id()) != peer->id || m.vid().v != e.message
						|| Identity(FirstPost(qs(m.vmessage()))) != Identity(e.post)) continue;
					auto state = State();
					if (const auto reactions = m.vreactions()) {
						const auto &list = reactions->data();
						if (list.is_min()) return;
						auto ordered = std::vector<std::pair<int,Data::ReactionId>>();
						for (const auto &count : list.vresults().v) {
							const auto &r = count.data();
							if (!r.vchosen_order()) continue;
							const auto id = Data::ReactionFromMTP(r.vreaction());
							if (id.empty() || id.paid()) continue;
							ordered.emplace_back(r.vchosen_order()->v,id);
							if (IsHeart(id)) state.heart = true;
						}
						std::stable_sort(ordered.begin(),ordered.end(),[](const auto &a,const auto &b){return a.first<b.first;});
						for (const auto &[order,id] : ordered) state.chosen.push_back(id);
					}
					value = std::move(state);
					return;
				}
			});
			done(std::move(value));
		};
		const auto failed = [=] { done(std::nullopt); };
		if (const auto channel = peer->asChannel()) {
			api->request(MTPchannels_GetMessages(channel->inputChannel(),inputs)).done(read).fail(failed).handleAllErrors().send();
		} else {
			api->request(MTPmessages_GetMessages(inputs)).done(read).fail(failed).handleAllErrors().send();
		}
	}
	void reactionDone(int token, QString key, quint64 version, std::optional<bool> actual, QString error) {
		if (token != gen) return;
		auto it = intents.find(key);
		if (it == intents.end()) return;
		if (actual) confirmed[key] = *actual;
		it->busy = false;
		if (it->version != version) { drain(key); return; }
		const auto intent = it.value();
		intents.erase(it);
		if (actual && *actual == intent.on && intent.learnId && permitted()) catalog.recordLike(intent.learnId,*actual);
		NoteJournal(session,error.isEmpty() ? JournalEvent::ReactionApplied : JournalEvent::ReactionFailed);
		if (!error.isEmpty()) controller->showToast(error);
		notify();
	}
	void drain(QString key) {
		auto it = intents.find(key);
		if (it == intents.end() || it->busy || !permitted()) return;
		it->busy = true;
		const auto token = gen;
		const auto pending = it.value();
		const auto finish = [=,this](std::optional<bool> actual, QString reason = {}) {
			reactionDone(token,key,pending.version,actual,std::move(reason));
		};
		readHeart(pending.entry,[=,this](std::optional<State> state) {
			if (token != gen || !permitted()) return;
			if (!state) { finish({},Local("Could not verify this reaction in Telegram.","Не удалось проверить реакцию в Telegram.")); return; }
			if (state->heart == pending.on) { finish(state->heart); return; }
			if (intents.value(key).version != pending.version) { finish(state->heart); return; }
			const auto peer = session.data().peerLoaded(PeerId(pending.entry.peer));
			if (!peer) { finish(state->heart); return; }
			state->chosen.removeIf(IsHeart);
			if (pending.on) state->chosen.push_back(Heart);
			const auto cap = std::max(1,session.appConfig().get<int>(
				session.premium() ? "reactions_user_max_premium" : "reactions_user_max_default",session.premium()?3:1));
			while (state->chosen.size() > cap) state->chosen.removeFirst();
			auto choices = QVector<MTPReaction>();
			for (const auto &id : state->chosen) choices.push_back(Data::ReactionToMTP(id));
			using Flag = MTPmessages_SendReaction::Flag;
			const auto verify = [=,this] {
				if (token != gen || !permitted()) return;
				readHeart(pending.entry,[=](std::optional<State> outcome) {
					if (outcome && outcome->heart == pending.on) finish(outcome->heart);
					else finish(outcome ? std::optional<bool>{outcome->heart} : std::nullopt,
						Local("Telegram hasn't confirmed the reaction.", "Telegram не подтвердил реакцию."));
				});
			};
			api->request(MTPmessages_SendReaction(MTP_flags(choices.empty()?Flag():Flag::f_reaction),
				peer->input(),MTP_int(pending.entry.message),MTP_vector<MTPReaction>(std::move(choices)))
			).done([=,this](const MTPUpdates &updates) {
				const QPointer<Impl> guard(this);
				session.api().applyUpdates(updates);
				if (guard) verify();
			}).fail([=](const MTP::Error &error) {
				if (error.type() == u"MESSAGE_NOT_MODIFIED") verify();
				else finish(state->heart, error.type().startsWith(u"FLOOD_WAIT")
					? Local("Telegram asked to wait before reacting again.", "Telegram просит подождать перед следующей реакцией.")
					: Local("Telegram rejected the reaction.", "Telegram отклонил реакцию."));
			}).handleAllErrors().send();
		});
	}
	void react(FeedEntry entry, bool on, quint64 learnId=0) {
		if (!entry.peer || entry.message <= 0) return;
		const auto key = ShareKey(entry.peer,entry.message);
		auto &intent = intents[key];
		intent.entry = std::move(entry); intent.on = on; ++intent.version; intent.learnId = learnId;
		drain(key);
	}
	QHash<QString, quint64> reactionSequence;
	quint64 reactionSerial = 0;
	void toggle(const FeedEntry &e) {
		if (!permitted() || e.post.isEmpty()) return;
		const auto id = Identity(e.post);
		const auto on = !liked(e);
		const auto serial = ++reactionSerial;
		reactionSequence.insert(id, serial);
		const auto share = e.peer != PeerId(ChannelId(kSourceChannel)).value;
		const auto localOnly = share && (e.localOnly || !session.settings().clipsPreferences().reactToShares);
		if (share) {
			auto lib = library();
			auto array = QJsonArray();
			auto saved = e; saved.localOnly = localOnly;
			if (on) array.append(Encode(saved));
			for (const auto &v : lib.value(u"likes"_q).toArray()) {
				if (array.size() < 2000 && Identity(Decode(v).post) != id) array.append(v);
			}
			lib.insert(u"likes"_q,array); save(std::move(lib));
		}
		if (localOnly) reactionSequence.remove(id);
		else if (!share) {
			reactionSequence.remove(id);
			react(e,on,trainingId(e));
		} else {
			react(e,on);
			const auto tid = trainingId(e);
			locate(e,[=,this](HistoryItem *item) {
				if (reactionSequence.value(id) != serial || !permitted()) return;
				reactionSequence.remove(id);
				if (item) react(make(item,FirstPost(item->originalText().text),true),on,tid);
			});
		}
		// Freeze Liked membership until refresh: an accidental unlike must be
		// reversible without changing the displayed clip or scroll position.
		notify();
	}
	quint64 catalogId(const FeedEntry &e) const {
		if (!permitted() || tab != FeedTab::ForYou || anchor || e.channelPost <= 0
			|| e.peer != PeerId(ChannelId(kSourceChannel)).value
			|| std::none_of(snapshot.entries.begin(),snapshot.entries.end(),[&](const FeedEntry &item) {
				return item.key == e.key && item.post == e.post && item.channelPost == e.channelPost;
			})) return 0;
		return PostId(e.post).toULongLong();
	}
	quint64 trainingId(const FeedEntry &e) const {
		const auto &prefs = session.settings().clipsPreferences();
		return (scope || prefs.recommendations || prefs.shuffle) ? catalogId(e) : 0;
	}
	void flushViewing() {
		if (viewing.id && viewing.seconds > 0 && permitted() && tab == FeedTab::ForYou
			&& !anchor) {
			catalog.recordViewing(viewing.id,viewing);
		}
		viewing = {};
	}
	void sampleMedia(const FeedEntry &e, double pos, double duration, int slide, int count,
			const QUrl &canonical,const QString &author) {
		if (!permitted() || !std::isfinite(pos) || !std::isfinite(duration) || pos < 0 || duration < 0
				|| (duration == 0 && count <= 0) || count < 0 || (count > 0 && (slide < 0 || slide >= count))) return;
		const auto time = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
		const auto same=recentKey==e.key;
		if(!same || time-lastTick>1.2) {recentKey=e.key;recentTicks=0;}
		if(!same || time-lastTick>=0.25) {
			lastTick=time;
			if(++recentTicks==5 && session.settings().clipsPreferences().saveHistory) {
				RecordWatch(session,canonical.isEmpty()?e.post:canonical,author);
			}
		}
		const auto tid = trainingId(e);
		if (!tid) return;
		if (viewing.id && viewing.id != tid) flushViewing();
		std::optional<std::pair<double,double>> progress;
		if (duration > 0) progress = { pos,duration };
		viewing.sample(tid,time,progress,slide,count);
		if (!viewing.completed && viewing.points() >= 3) {
			viewing.completed = true;
			catalog.recordViewing(tid,viewing);
		}
	}
	void openBot(const QString &token) {
		const auto weak = QPointer<Impl>(this);
		ResolvePinned(session,*api,u"pawlygrambot"_q,UserId(Policy::ConsentBot),[weak,token](PeerData *peer) {
			if (!weak) return;
			const auto bot = peer ? peer->asUser() : nullptr;
			if (!bot || !bot->isBot()) {
				weak->controller->showToast(Local("Couldn't verify the PawlyGram bot.","Не удалось подтвердить бота PawlyGram."));
				return;
			}
			if (bot->botInfo->startToken != token) {
				bot->botInfo->startToken = token;
				bot->session().changes().peerUpdated(bot,Data::PeerUpdate::Flag::BotStartToken);
			}
			// Native start button only: never invoke the acceptance callback.
			if (weak) weak->controller->showPeerHistory(bot,Window::SectionShow::Way::Forward,ShowAtTheEndMsgId);
		});
	}
	void viewed(const FeedEntry &e) {
		const auto identity=Identity(e.post);
		if (permitted() && tab!=FeedTab::ForYou && !identity.isEmpty() && !discussionProbed.contains(identity)
				&& !counts.contains(identity) && session.settings().clipsPreferences().showComments) {
			discussionProbed.insert(identity);
			const auto token=gen;
			locate(e,[this,token,identity](HistoryItem *item) {
				if (gen==token && item && counts.contains(identity)) notify();
			});
		}
		if (const auto tid = trainingId(e); tid && tid != lastDisplay) {
			lastDisplay = tid; catalog.noteDisplay(tid);
		}
		if (!permitted() || tab != FeedTab::Friends || !e.peer || e.message <= 0) return;
		auto lib = library();
		auto seen = lib.value(u"seen"_q).toArray();
		if (seen.contains(e.key)) return;
		seen.prepend(e.key);
		while (seen.size() > 5000) seen.removeLast();
		lib.insert(u"seen"_q, seen);
		save(std::move(lib));
	}
};

FeedSession::FeedSession(not_null<Window::SessionController*> controller)
: _impl(std::make_unique<Impl>(controller)) {}
FeedSession::~FeedSession() = default;
void FeedSession::open(FeedTab tab, std::function<void(const FeedSnapshot&)> callback) {
	_impl->anchor.reset(); _impl->scope.reset();
	_impl->start(tab, std::move(callback));
}
void FeedSession::openShared(const QUrl &post, quint64 peer, int message,
		std::function<void(const FeedSnapshot&)> callback) {
	auto e = FeedEntry();
	e.post = CanonicalPost(post.toString()); e.peer = peer; e.message = message;
	e.key = peer && message>0 ? ShareKey(peer,message) : Identity(e.post);
	_impl->anchor = e; _impl->scope.reset();
	_impl->start(FeedTab::Friends, std::move(callback));
}
void FeedSession::openScope(RankScope scope, std::function<void(const FeedSnapshot&)> callback) {
	if (!scope.key || (scope.kind == RankScope::Kind::Topic && scope.key > 65535)) return;
	_impl->anchor.reset(); _impl->scope = scope;
	_impl->start(FeedTab::ForYou, std::move(callback));
}
bool FeedSession::acceptResolved(const FeedEntry &entry,const QString &actualId,const QString &musicId) const {
	if (!_impl->permitted()) return false;
	if (!_impl->scope) return true;
	// Scoped rows were bound to exactly this (id, mid) by the checked PGC2
	// part and re-read in the pinned source channel before insertion.
	bool ok = false;
	const auto id = actualId.toULongLong(&ok);
	if (!ok || !id || _impl->catalogId(entry) != id) return false;
	if (_impl->scope->kind == RankScope::Kind::Sound && !musicId.isEmpty()) {
		const auto sound = musicId.toULongLong(&ok);
		if (!ok || sound != _impl->scope->key) return false;
	}
	return true;
}
void FeedSession::skipResolved(const FeedEntry &entry) {
	if (!_impl->scope || !_impl->catalogId(entry)) return;
	const auto state = QPointer<Impl>(_impl.get());
	const auto token = state->gen;
	const auto key = entry.key;
	QTimer::singleShot(0,state,[state,token,key] {
		if (!state || token != state->gen || !state->permitted()) return;
		auto &rows = state->snapshot.entries;
		if (!rows.removeIf([&](const FeedEntry &e) { return e.key == key; })) return;
		// Keep the verified key in the dedup set for this collection. In
		// particular, stale resolver metadata may not reinsert the same row.
		if (rows.size() < 6 && state->snapshot.hasMore && !state->snapshot.loading) state->next();
		else state->notify();
	});
}
void FeedSession::mark(const FeedEntry &entry, int value) {
	const auto id = _impl->catalogId(entry);
	if (!id || (value != -1 && value != 1)) return;
	if (!_impl->catalog.mark(id,value)) return;
	if (value < 0) {
		const auto key = entry.key;
		_impl->snapshot.entries.removeIf([=](const auto &row) { return row.key == key; });
	}
	_impl->notify();
}
void FeedSession::hideAuthor(const FeedEntry &entry, const QString &name) {
	const auto id = _impl->catalogId(entry);
	if (!id) return;
	if (!_impl->catalog.hideAuthor(id,name)) return;
	_impl->start(FeedTab::ForYou,_impl->callback);
}
QString FeedSession::reason(const FeedEntry &entry) const {
	const auto id = _impl->catalogId(entry);
	return id ? _impl->catalog.reason(id) : QString();
}
QList<QPair<int,QString>> FeedSession::topics(const FeedEntry &entry) const {
	const auto id = _impl->catalogId(entry);
	return id ? _impl->catalog.topics(id) : QList<QPair<int,QString>>{};
}
void FeedSession::before() {
	if (!_impl->anchor || !_impl->permitted() || !_impl->snapshot.hasBefore || _impl->snapshot.loading) return;
	_impl->snapshot.loading = true;
	_impl->chatWindow(_impl->gen, -1);
}
void FeedSession::more() {
	if (_impl->snapshot.loading) return;
	_impl->pageBudget = _impl->tab == FeedTab::ForYou ? 10 : 4;
	_impl->next();
}
void ForgetConsentAndOpenBot(not_null<Window::SessionController*> controller) {
	auto &session=controller->session();
	auto lib=QJsonDocument::fromJson(session.settings().clipsLibrary()).object();
	lib.remove(u"v1Checked"_q); lib.remove(u"v1Receipt"_q);
	session.settings().setClipsLibrary(QJsonDocument(lib).toJson(QJsonDocument::Compact));
	session.saveSettings();
	const auto weak=base::make_weak(controller.get());
	SetCacheAccess(session,0);
	CancelChatCovers(session);
	AccessRevoked().fire_copy(&session);
	if (!weak) return;
	ResolvePinned(session,session.api(),u"pawlygrambot"_q,UserId(Policy::ConsentBot),[weak](PeerData *p){
		if (!weak) return;
		if (p && p->asUser() && p->asUser()->isBot()) weak->showPeerHistory(p,Window::SectionShow::Way::Forward);
		else weak->showToast(Local("Couldn't verify the PawlyGram bot.","Не удалось подтвердить бота PawlyGram."));
	});
}
void FeedSession::withdraw(int mid) {
	if (mid<=0 || !_impl->permitted()) return;
	_impl->withdrawn.insert(mid);
	if (_impl->tab == FeedTab::ForYou) {
		_impl->snapshot.entries.removeIf([=](const auto &row) { return row.channelPost == mid; });
		_impl->notify();
	}
}
void FeedSession::openRules() { _impl->openBot(u"rules"_q); }
void FeedSession::report(const FeedEntry &entry) {
	if (!_impl->permitted()) return;
	const auto id = PostId(entry.post);
	if (id.isEmpty()) return;
	const QPointer<Impl> guard(_impl.get());
	_impl->locate(entry,[guard,id](HistoryItem *item) {
		if (!guard || !guard->permitted()) return;
		if (item) guard->openBot(u"report_"_q + id);
		else guard->controller->showToast(Local("This clip couldn't be verified in the public channel.",
			"Этот клип не удалось подтвердить в публичном канале."));
	});
}
std::optional<int> FeedSession::commentCount(const FeedEntry &e) const {
	if (!_impl->permitted()) return std::nullopt;
	const auto it=_impl->counts.constFind(Identity(e.post));
	return it==_impl->counts.cend()?std::nullopt:std::optional<int>(it.value());
}
bool FeedSession::canSave(const FeedEntry &e) const {
	if (!_impl->permitted()) return false;
	const auto item = _impl->original(e);
	return item && !item->forbidsSaving() && item->history()->peer->allowsForwarding();
}
bool FeedSession::liked(const FeedEntry &entry) const { return _impl->liked(entry); }
void FeedSession::toggleLike(const FeedEntry &entry) { _impl->toggle(entry); }
void FeedSession::markViewed(const FeedEntry &entry) { _impl->viewed(entry); }
void FeedSession::sample(const FeedEntry &e, double timeSeconds, double durationSeconds, int slide, int count, const QUrl &canonical, const QString &author) {
	_impl->sampleMedia(e, timeSeconds, durationSeconds, slide, count, canonical, author);
}
void FeedSession::endViewing() { _impl->flushViewing(); _impl->recentKey.clear(); _impl->recentTicks=0; }
void FeedSession::openComments(const FeedEntry &entry, std::function<void()> beforeOpen) {
	if (!_impl->permitted()) return;
	const auto weak=base::make_weak(_impl->controller.get());
	_impl->locate(entry, [this,weak,beforeOpen=std::move(beforeOpen)](HistoryItem *item) {
		if (item && item->repliesAreComments()) {
			const auto full=item->fullId();
			NoteJournal(_impl->session,JournalEvent::ThreadOpened);
			if(beforeOpen) beforeOpen();
			if(weak) if(auto current=weak->session().data().message(full);current&&current->repliesAreComments())
				OpenDiscussion(weak.get(),current);
		} else {
			_impl->controller->showToast(Local("No verified discussion is available for this clip.",
				"Подтверждённое обсуждение для этого клипа недоступно."));
		}
	});
}
void FeedSession::openSource(const FeedEntry &e) {
	if (!_impl->permitted() || !e.peer || e.message <= 0) return;
	const auto peer = _impl->session.data().peerLoaded(PeerId(e.peer));
	if (!peer) return;
	if (const auto item = _impl->original(e); item && !e.channelPost
			&& _impl->session.settings().clipsPreferences().prepareReply
			&& !item->topicRootId() && !peer->isBroadcast()) {
		const auto history = item->history();
		const auto draft = history->localDraft({}, {});
		if (!history->localEditDraft({}, {}) && (!draft || !draft->reply.replying())) {
			auto next = draft ? std::make_unique<Data::Draft>(*draft) : std::make_unique<Data::Draft>();
			next->reply.messageId = item->fullId();
			history->setLocalDraft(std::move(next));
			_impl->session.changes().entryUpdated(history, Data::EntryUpdate::Flag::LocalDraftSet);
		}
	}
	_impl->controller->showPeerHistory(peer, Window::SectionShow::Way::Forward, e.message);
}
void FeedSession::share(const FeedEntry &e) {
	if (!_impl->permitted() || e.post.isEmpty()) return;
	const auto controller = base::make_weak(_impl->controller.get());
	const auto url = e.post.toString();
	Window::ShowChooseRecipientBox(_impl->controller, [controller, url](not_null<Data::Thread*> target) {
		return controller && controller->content()->shareUrl(target, url, {});
	});
}
} // namespace Pawlygram::Clips
