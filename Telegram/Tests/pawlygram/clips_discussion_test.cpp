// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_discussion.h"
#include <cstdio>
#include <cstdlib>

using namespace Pawlygram::Clips::Discussion;
int checks = 0;
void Check(bool ok,int line) {
	++checks;
	if (!ok) { std::fprintf(stderr,"discussion failure at line %d\n",line); std::exit(1); }
}
#define CHECK(...) Check((__VA_ARGS__),__LINE__)
int main() {
	auto o=Options{}; o.self=314;
	for(const auto &s:{QStringLiteral("[314]"),QStringLiteral("User [ `314` ]: warning"),QStringLiteral("\r\nСубъект [314]\nТекст [315]"),QString(128,QChar('x'))+QStringLiteral("[314]")}) CHECK(OwnNotice(s,314));
	for(const auto &s:{QStringLiteral("@314"),QStringLiteral("[314x]"),QStringLiteral("[0314]"),QStringLiteral("[+314]"),QStringLiteral("reason:314"),QStringLiteral("Somebody [315] and [314]"),QStringLiteral("Reason\n[314]"),QStringLiteral("[\t314]"),QStringLiteral("[３１４]"),QString(129,QChar('x'))+QStringLiteral("[314]")}) CHECK(!OwnNotice(s,314));
	CHECK(OwnNotice(QStringLiteral("🐕").repeated(128)+QStringLiteral("[314]"),314));
	CHECK(!OwnNotice(QStringLiteral("🐕").repeated(129)+QStringLiteral("[314]"),314));
	CHECK(OwnNotice(QStringLiteral("e\u0301").repeated(128)+QStringLiteral("[314]"),314));
	CHECK(!OwnNotice(QStringLiteral("[0]"),0));
	CHECK(InThread(110,100,100,0,false));
	CHECK(InThread(110,100,108,100,false));
	CHECK(!InThread(110,100,100,99,false));
	CHECK(!InThread(110,100,100,100,true));
	CHECK(!InThread(110,100,109,0,false));
	CHECK(!InThread(110,100,111,100,false));
	CHECK(!InThread(110,0,1,100,false));
	CHECK(!InThread(100,100,100,100,false));
	CHECK(!InThread(99,100,90,100,false));
	CHECK(!InThread(110,100,0,100,false));
	auto warning=Comment{1,0,0,GroupHelp,QStringLiteral("[314]"),Kind::Text,false};
	o.ignored.insert(GroupHelp);
	CHECK(Visible(warning,o));
	warning.forwarded=true; CHECK(!Visible(warning,o));
	warning.forwarded=false; warning.text=QStringLiteral("[315]"); CHECK(!Visible(warning,o));
	warning.author=GroupHelp+(quint64(1)<<48); CHECK(Visible(warning,o));
	QMap<int,Comment> rows;
	const auto add=[&](int id,int parent,int hearts,quint64 author,Kind kind=Kind::Text) { rows.insert(id,{id,parent,hearts,author,{},kind,false}); };
	add(101,100,2,11);add(103,100,1,12);add(104,101,99,13);add(105,104,999,14);
	add(106,100,2,15);add(107,100,0,16,Kind::Voice);add(108,100,0,17,Kind::Sticker);
	CHECK(Rows(rows,o,{})==std::vector<Row>({{106},{101},{104,1},{101,1,1},{103},{108},{107}}));
	CHECK(Rows(rows,o,{101})==std::vector<Row>({{106},{101},{104,1},{105,1},{101,1,1},{103},{108},{107}}));
	o.popular=false; CHECK(Rows(rows,o,{})==std::vector<Row>({{108},{107},{106},{103},{101},{104,1},{101,1,1}}));
	o.ignored.insert(11);o.voice=false;o.stickers=false;
	CHECK(Rows(rows,o,{})==std::vector<Row>({{106},{104},{105,1},{103}}));
	o.ignored.insert(13);CHECK(Rows(rows,o,{})==std::vector<Row>({{106},{105},{103}}));
	add(114,116,0,18);add(116,114,0,18);add(117,117,0,18);
	CHECK(Rows(rows,o,{})==std::vector<Row>({{117},{114},{116,1},{106},{105},{103}}));
	for(int bits=0;bits<32;++bits) {
		const bool enabled=bits&1,eligible=bits&2,chat=bits&4,found=bits&8,history=bits&16;
		CHECK(Relationship(enabled,eligible,chat,found,history)==
			(!enabled||!eligible||!chat?Relation::None:found?Relation::Friend:history?Relation::Known:Relation::None));
	}
	for(int depth=1;depth<=60;++depth) {
		QMap<int,Comment> chain; for(int i=1;i<=depth;++i) chain.insert(i,{i,i-1,depth-i,18,{},Kind::Text,false});
		const auto all=Rows(chain,o,{1}); CHECK(int(all.size())==depth+(depth>2?1:0));
		CHECK(all.front()==Row({1}));
		for(int j=1;j<depth;++j) CHECK(all[j]==Row({j+1,1}));
	}
	std::printf("%d discussion checks passed\n",checks);
}
