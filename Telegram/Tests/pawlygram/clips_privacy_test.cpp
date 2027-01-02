// Standalone: no Telegram network, accounts, API credentials or deletion actions.
#include "pawlygram/clips_privacy.h"
#include <iostream>
#include <cstdlib>
using namespace Pawlygram::Clips::Privacy;
constexpr BareId Me = 42;
constexpr auto GroupPeer = Peer{Peer::Type::Channel, Group};
constexpr auto SourcePeer = Peer{Peer::Type::Channel, Source};
constexpr auto User = Peer{Peer::Type::User, Me};
int checks = 0;
void check(bool value, int line) {
	++checks;
	if (!value) { std::cerr << "check failed at " << line << "\n"; std::exit(1); }
}
#define C(...) check((__VA_ARGS__), __LINE__)
Message root() {
	auto m = Message();
	m.kind = Message::Kind::Normal;
	m.id = 5; m.chat = GroupPeer; m.from = m.forwardedFrom = SourcePeer;
	m.channelPost = 77; m.text = QStringLiteral("https://www.tiktok.com/@demo/video/7580000000000000001");
	return m;
}
Message reply(Id id, Id root) {
	auto m = Message();
	m.kind = Message::Kind::Normal;
	m.id = id; m.chat = GroupPeer; m.from = User; m.reply = root;
	return m;
}
int main() {
	auto r = root();
	C(IsClipRoot(r));
	for (const auto path : {"photo","video"}) for (const int len : {11,12,19,24,25}) {
		r.text = QStringLiteral(" \nhttps://tiktok.com/@_.demo/%1/%2/\n").arg(QString::fromLatin1(path),QString(len,'1'));
		C(IsClipRoot(r) == (len>=12 && len<=24));
	}
	for (const auto text : {"https://www.tiktok.com.evil.example/@demo/video/7580000000000000001",
		"https://www.tiktok.com/@demo/video/7580000000000000001?share=1","A notice",
		"https://example.org/https://www.tiktok.com/@demo/video/7580000000000000001",
		"https://www.tiktok.com/@demo/video/7580000000000000001\nrule",
		"http://www.tiktok.com/@demo/video/7580000000000000001"}) {
		r.text = QString::fromUtf8(text); C(!IsClipRoot(r));
	}
	for (const auto kind : {Message::Kind::Normal,Message::Kind::Empty,Message::Kind::Service}) {
		for (const auto type : {Peer::Type::None,Peer::Type::User,Peer::Type::Chat,Peer::Type::Channel}) {
			for (int field=0;field<3;++field) {
				r = root();r.kind=kind;
				(field==0?r.from:field==1?r.chat:r.forwardedFrom).type=type;
				C(IsClipRoot(r)==(kind==Message::Kind::Normal && type==Peer::Type::Channel));
			}
		}
	}
	r=root();r.channelPost=0;C(!IsClipRoot(r));
	r=root();r.from.id++;C(!IsClipRoot(r));
	auto a=reply(101,5),b=reply(103,99),c=reply(104,6);b.top=5;
	C(OwnRoot(a,Me)==5);C(OwnRoot(b,Me)==5);C(!OwnRoot(c,0));C(!OwnRoot(a,Me+1));
	for(int top : {-1,0,1,5,101,103,104}) {
		auto changed=b;changed.top=top;
		C(OwnRoot(changed,Me)==(top>0 && top<103 ? std::optional(top) : std::nullopt));
	}
	for(const auto type:{Peer::Type::None,Peer::Type::User,Peer::Type::Chat,Peer::Type::Channel}) {
		auto changed=b;changed.replyPeer={type,Group};
		C(OwnRoot(changed,Me).has_value()==(type==Peer::Type::None||type==Peer::Type::Channel));
		changed=b;changed.from={type,Me}; C(OwnRoot(changed,Me).has_value()==(type==Peer::Type::User));
		changed=b;changed.chat={type,Group};C(OwnRoot(changed,Me).has_value()==(type==Peer::Type::Channel));
	}
	r=root();auto in=std::vector<Message>{c,b,b,a};
	auto page=Verify(Me,0,in,{r});C(page && page->checked==3 && page->unresolved==1 && page->next==101);
	C(page->targets==Roots({{101,5},{103,5}}));
	C(!Verify(Me,101,in,{r}));C(!Verify(0,0,in,{r}));C(!Verify(Me,-4,in,{r}));
	C(!Verify(Me,0,std::vector<Message>(101,a),{r}));
	C(Verify(Me,0,{},{})->next==0);C(Verify(Me,0,{c},{})->next==104);
	auto restricted=Verify(Me,0,in,{});C(restricted && restricted->targets.empty() && restricted->unresolved==3);
	const auto confirmed=page->targets;
	C(Revalidate(Me,Me,confirmed,{a,b,c})==Ids({101,103}));
	C(Revalidate(Me,Me+1,confirmed,{a,b,c}).empty());C(Revalidate(0,0,confirmed,{a,b,c}).empty());
	auto other=b;other.from={Peer::Type::Channel,Me};auto moved=a;moved.top=4;
	C(Revalidate(Me,Me,confirmed,{moved,other,c}).empty());
	C(Revalidate(Me,Me,confirmed,{b,b})==Ids({103}));
	C(Revalidate(Me,Me,confirmed,std::vector<Message>(101,a)).empty());
	auto service=b;service.kind=Message::Kind::Service;
	auto empty=a;empty.kind=Message::Kind::Empty;
	C(ConfirmAbsent({101,103},{empty,service})==Ids({101}));
	C(ConfirmAbsent({101,103},{a,b}).empty());C(ConfirmAbsent({101,103},{})==Ids({101,103}));
	C(ConfirmAbsent({-1,103},{}).empty());
	C(ConfirmAbsent({101,103},{c}).empty());
	C(Revalidate(Me,Me,confirmed,{other,b}).empty());
	C(Revalidate(Me,Me,confirmed,{b,other}).empty());
	auto invalidRoot=r;invalidRoot.channelPost=0;
	C(Verify(Me,0,in,{r,invalidRoot})->targets.empty());
	C(Verify(Me,0,in,{invalidRoot,r})->targets.empty());
	std::cout << checks << " privacy scope checks passed; no network or destructive operations.\n";
}
