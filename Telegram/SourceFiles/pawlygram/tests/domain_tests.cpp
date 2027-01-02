// PawlyGram Desktop. See LICENSE for licensing details.
// Standalone Qt Core/Network regression suite. No network or account needed.
#include "pawlygram/clips_domain.h"
#include "pawlygram/clips_index.h"
#include "pawlygram/clips_topics.h"
#include "pawlygram/clips_interests.h"
#include <algorithm>
#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QtEndian>
#include <cstdio>
#include <cstdlib>

using namespace Pawlygram::Clips;
namespace {
int Checks = 0;
#define CHECK(e) do { ++Checks; if (!(e)) { std::fprintf(stderr, "line %d: %s\n",__LINE__,#e); std::exit(1); } } while(false)

QByteArray Html(QByteArray scope) {
	return "<ScRiPt type='application/json' id=\"__UNIVERSAL_DATA_FOR_REHYDRATION__\">{\"__DEFAULT_SCOPE__\":{" + scope + "}}</SCRIPT>";
}
QByteArray Detail(QByteArray post) {
	return Html("\"webapp.video-detail\":{\"itemInfo\":{\"itemStruct\":" + post + "}}");
}
QByteArray Sha(QByteArray data) {
	return QCryptographicHash::hash(data,QCryptographicHash::Sha256).toHex();
}
QByteArray Seal(QByteArray bytes) {
	bytes.replace(32,32,QCryptographicHash::hash(bytes.first(32)+bytes.mid(64),QCryptographicHash::Sha256));
	return bytes;
}

void CheckMetadata() {
	const auto post = QByteArrayLiteral(R"pg({"id":"7300000000000000002","author":{"uniqueId":"sample"},"video":{"playAddr":"https://v16-webapp-prime.tiktok.com/576.mp4","width":576,"height":1024,"bitrate":821830,"bitrateInfo":[{"Bitrate":821830,"CodecType":"h264","PlayAddr":{"Width":576,"Height":1024,"UrlList":["https://v16-webapp-prime.tiktok.com/576.mp4","https://v19-webapp-prime.tiktok.com/576.mp4"]}},{"Bitrate":777047,"CodecType":"h265_hvc1","PlayAddr":{"Width":1080,"Height":1920,"UrlList":["https://v16-webapp-prime.tiktok.com/1080.mp4","https://v19-webapp-prime.tiktok.com/1080.mp4"]}}]}})pg");
	const auto id = QStringLiteral("7300000000000000002");
	const auto link = QStringLiteral("https://www.tiktok.com/@sample/video/") + id;
	const auto expected = QUrl(link);
	for (const auto host : {"m.tiktok.com","tiktok.com","www.tiktok.com"}) {
		const auto u = QStringLiteral("https://%1/@sample/video/%2/?track=1#anchor").arg(QLatin1String(host),id);
		CHECK(CanonicalPost(u) == expected);
		CHECK(FirstPost(QStringLiteral("тест (") + u + QLatin1Char(')')) == expected);
		CHECK(ShareNote(QStringLiteral("строка\n") + u) == QStringLiteral("строка"));
	}
	CHECK(!CanonicalPost(QStringLiteral("https://vm.tiktok.com/X_ab/")).isEmpty());
	CHECK(!CanonicalPost(QStringLiteral("https://www.tiktok.com/t/ab-C/")).isEmpty());
	for (const auto bad : {"http://www.tiktok.com/@sample/video/7300000000000000002",
			"https://www.tiktok.com.example.org/@sample/video/7300000000000000002",
			"https://user@www.tiktok.com/@sample/video/7300000000000000002",
			"https://www.tiktok.com:443/@sample/video/7300000000000000002",
			"https://tiktok.com/abcd","https://www.tiktok.com/t/x/",
			"https://vm.tiktok.com/abcd/extra","https://www.tiktok.com/@sample/video/12"}) {
		CHECK(CanonicalPost(QString::fromLatin1(bad)).isEmpty());
	}
	CHECK(FirstPost(QStringLiteral("x") + link).isEmpty());
	CHECK(FirstPost(QStringLiteral("https://evil.example/") + link).isEmpty());
	CHECK(ShareNote(QLatin1Char('(') + link + QLatin1Char(')')).isEmpty());
	CHECK(ReadPage(QByteArray(2,char(0xff)),id).clips.isEmpty());
	CHECK(ReadPage(QByteArray(kMaxPageBytes+1,'x'),id).clips.isEmpty());
	const auto page = ReadPage(Detail(post),id);
	CHECK(page.clips.size() == 1 && page.issue.isEmpty() && !page.providerCode);
	const auto c = page.clips.front();
	CHECK(c.link == expected && c.sourceSize == QSize(576,1024));
	CHECK(c.quality(true).fileName() == QStringLiteral("1080.mp4"));
	CHECK(c.quality(false).fileName() == QStringLiteral("576.mp4"));
	CHECK(c.quality(true,{c.quality(true)}).host() == QStringLiteral("v19-webapp-prime.tiktok.com"));
	CHECK(c.quality(true,{c.quality(true),c.quality(true,{c.quality(true)})}).fileName() == QStringLiteral("576.mp4"));
	CHECK(c.quality(false,{c.media}).host() == QStringLiteral("v19-webapp-prime.tiktok.com"));
	CHECK(!ReadPage(Detail(post),QStringLiteral("7300000000000000099")).clips.size());
	const auto ad = QByteArray(post).replace("\"author\":","\"isAd\":true,\"author\":");
	CHECK(ReadPage(Detail(ad),id).clips.isEmpty());
	const auto disallowed = QByteArray(post).replace("\"author\":","\"downloadOff\":true,\"author\":");
	CHECK(!ReadPage(Detail(disallowed),id).clips.front().canSave);
	const auto feed = Html("\"webapp.video-detail\":{\"statusCode\":10216},\"webapp.foryou.video\":{\"itemList\":[" + post + "]}");
	CHECK(ReadPage(feed, id).clips.size() == 1);
	auto removed = ReadPage(feed,QStringLiteral("7300000000000000099"));
	CHECK(removed.clips.isEmpty() && removed.providerCode == 10216);
	auto album = QByteArrayLiteral(R"pg({"id":"7300000000000000002","author":{"uniqueId":"sample"},"imagePost":{"images":[{"imageURL":{"UrlList":["https://a.tiktokcdn.com/1.jpg"]}},{"imageUrl":"https://a.tiktokcdn.com/2.jpg","livePhoto":{"playAddr":"https://b.tiktokcdn.com/2.mp4"}}]},"music":{"id":"55","playUrl":"https://a.tiktokcdn.com/audio"},"statsV2":{"playCount":"123"}})pg");
	auto photo = ReadPage(Detail(album),id);
	CHECK(photo.clips.size() == 1);
	const auto &p = photo.clips.front();
	CHECK(p.photos.size() == 2 && p.motion.size() == 2 && p.motion[0].isEmpty() && p.motion[1].fileName() == QStringLiteral("2.mp4"));
	CHECK(p.audio.fileName() == QStringLiteral("audio") && p.views == 123 && p.link.path().contains(QStringLiteral("/photo/")));
	CHECK(ReadPage(Detail(QByteArray(album).replace("https://a.tiktokcdn.com/1.jpg","https://a.tiktokcdn.com.evil.example/1.jpg")),id).clips.isEmpty());
	const auto withoutMedia = Detail(QByteArrayLiteral(R"pg({"id":"7300000000000000002","video":{"cover":"https://a.tiktokcdn.com/art.jpg"}})pg"));
	CHECK(PreviewCovers(withoutMedia,id).size() == 1);
	CHECK(PreviewCovers(withoutMedia,QStringLiteral("999999999999")).isEmpty());
	CHECK(PreviewCovers(QByteArray(withoutMedia).replace("\"video\":","\"privateItem\":true,\"video\":"),id).isEmpty());
	const auto legacy = QByteArray("<script id=\"SIGI_STATE\">{\"ItemModule\":{\"7300000000000000002\":")
		+ QByteArray(post).replace("{\"uniqueId\":\"sample\"}","\"sample\"")
		+ "},\"UserModule\":{\"users\":{\"sample\":{\"uniqueId\":\"sample\"}}}}</script>";
	CHECK(ReadPage(legacy,id).clips.size() == 1);
	CHECK(ReadPage(legacy,QString()).clips.isEmpty());
	bool callback = false;
	{
		QObject context;
		ResolvePost(QUrl(QStringLiteral("https://not-tiktok.example")), &context,[&](Page){ callback = true; });
	}
	QCoreApplication::processEvents();
	CHECK(!callback);
	{
		QObject context;
		ResolvePost(QUrl(QStringLiteral("https://not-tiktok.example")), &context,[&](Page p){
			CHECK(!p.issue.isEmpty() && p.clips.isEmpty()); callback = true;
		});
		QCoreApplication::processEvents();
	}
	CHECK(callback);
}

void CheckTopics() {
	const auto &t=TopicRules::Default();
	CHECK(t.names().size()==89 && !t.names().contains(103));
	const auto search=t.search(QStringLiteral("#hotline_miami"));
	CHECK(std::find(search.begin(),search.end(),1)!=search.end());
	const auto hits=t.classify({{QStringLiteral("desc"),QStringLiteral("#hotline_miami #ванпанчмен #грустноещп")}});
	CHECK(hits.contains(1)&&hits.contains(108)&&hits.contains(28)&&!hits.contains(103));
	InstallTopicRules({TopicEntry{999,QStringLiteral("Cars"),{QStringLiteral("cars")},true}},250);
	auto mod=CurrentTopicRules();
	CHECK(mod.search(QStringLiteral("#cars"))==std::vector<uint16_t>{999});
	CHECK(!mod.names().contains(101));
	InstallTopicRules({TopicEntry{222,QStringLiteral("Old"),{},true}},249);
	CHECK(CurrentTopicRules().names().contains(999));
	RepostSummary summary;
	const auto repost=QJsonObject{{QStringLiteral("id"),QStringLiteral("7300000000000000002")},{QStringLiteral("desc"),QStringLiteral("#fyp#cars")}};
	summary.analyze(repost,mod);summary.analyze(repost,mod);
	CHECK(summary.matched==1&&summary.count()==1&&summary.interests().at(999)==9.);
	auto media=QUrl(QStringLiteral("https://www.tiktok.com/@demo/video/7580000000000000001"));
	auto text=QStringLiteral("Заявки PawlyGram · №8\n")+media.toString()+QStringLiteral("\nОткрыть\n47.1.r - @demo/v/7580000000000000001\n48.2.a 28,107 @other/p/7580000000000000002");
	ReviewSource bot{9011045578LL,9011045578LL,42,false,true};
	auto cards=ParseReviewCards(bot,text,media);
	CHECK(cards.size()==2&&!cards.front().approved&&cards.back().approved&&cards.back().topics.size()==2);
	CHECK(ParseReviewCards(bot,text+QStringLiteral("\n47.1.r - @demo/v/7580000000000000001"),media).empty());
	CHECK(ParseReviewCards(bot,QString(text).replace(QStringLiteral("28,107"),QStringLiteral("0")),media).empty());
	CHECK(ParseReviewCards(bot,QString(text).replace(QStringLiteral("demo/v/"),QStringLiteral("other/v/")),media).empty());
	for(auto invalid:{ReviewSource{42,bot.author,42,false,true},ReviewSource{bot.peer,42,42,false,true},ReviewSource{bot.peer,bot.author,42,true,true},ReviewSource{bot.peer,bot.author,42,false,false}}) {
		CHECK(ParseReviewCards(invalid,text,media).empty());
	}
	auto single=QStringLiteral("№15 · review · demo · v3\n")+media.toString()+QStringLiteral("\nОткрыть\nТемы — 28 Name, 107 Other");
	auto check=ParseReviewCards(bot,single,media);
	CHECK(check.size()==1&&check.front().number==15&&check.front().version==3&&!check.front().batch&&check.front().topics.size()==2);
	CHECK(ModerationTarget(QStringLiteral("Профиль [\x60" "42\x60]"),42));
	CHECK(!ModerationTarget(QStringLiteral("Профиль [142]"),42));
}

void CheckInterests() {
	const auto &t=TopicRules::Default();
	const auto data=EncodeInterests({{28,2.25},{1,-5.}});
	auto parsed=DecodeInterests(data,t);
	CHECK(parsed&&parsed->at(28)==2.25&&parsed->at(1)==-5.);
	const auto object=QJsonDocument::fromJson(data).object();
	CHECK(object.size()==3 && object.contains(QStringLiteral("version")) && object.contains(QStringLiteral("taxonomy")) && object.contains(QStringLiteral("topics")));
	const auto make=[](const QByteArray &v){return "{\"version\":1,\"taxonomy\":\"pawlygram-v3\",\"topics\":"+v+"}";};
	auto legacy=DecodeInterests(make("{\"103\":3,\"28\":2}"),t);
	CHECK(legacy&&legacy->size()==1&&legacy->at(28)==3.);
	for(const auto bad:{"{}","{\"1\":13}","{\"1\":\"9\"}","{\"01\":2}","{\"65536\":2}","{\"64999\":2}","{\"1.0\":3}","{\"0\":1}"})CHECK(!DecodeInterests(make(bad),t));
	CHECK(!DecodeInterests(QByteArray(kInterestFileLimit+1,' '),t));
	CHECK(!DecodeInterests(QByteArray(data).replace("pawlygram-v3","wrong"),t));
	for(const auto input:{"  @Sample_1  ","tiktok.com/@Sample_1/","https://m.tiktok.com/@Sample_1?source=share"})CHECK(RepostHandle(QString::fromLatin1(input))==QStringLiteral("sample_1"));
	for(const auto bad:{"https://example.test/@sample","https://u@tiktok.com/@sample","https://tiktok.com:443/@sample","@a.","@ab/c","http://tiktok.com/@demo"})CHECK(RepostHandle(QString::fromLatin1(bad)).isEmpty());
	const auto profile=QByteArrayLiteral(R"pg(<script id="__UNIVERSAL_DATA_FOR_REHYDRATION__">{"__DEFAULT_SCOPE__":{"webapp.user-detail":{"userInfo":{"user":{"uniqueId":"Sample","privateAccount":false,"secUid":"opaque-key"}}}}}</script>)pg");
	CHECK(PublicRepostKey(profile,QStringLiteral("sample"))==QStringLiteral("opaque-key"));
	CHECK(PublicRepostKey(profile,QStringLiteral("other")).isEmpty());
	CHECK(PublicRepostKey(QByteArray(profile).replace("false","true"),QStringLiteral("sample")).isEmpty());
	CHECK(PublicRepostKey(QByteArray(profile).replace("privateAccount","unrelated"),QStringLiteral("sample")).isEmpty());
	auto page=ReadGuestPage("{\"statusCode\":0,\"hasMore\":true,\"cursor\":17,\"itemList\":[{\"id\":\"7300000000000000002\"}]}");
	CHECK(page&&page->more&&page->cursor==QStringLiteral("17")&&page->items.size()==1);
	CHECK(!ReadGuestPage("{\"status_code\":4,\"hasMore\":false}"));
	CHECK(!ReadGuestPage("{\"status_code\":0}"));
	bool call=false;{QObject parent;AnalyzeReposts(QStringLiteral("@name."),&parent,{},[&](RepostError e,RepostSummary s){CHECK(e==RepostError::Profile&&s.count()==0);call=true;});QCoreApplication::processEvents();}
	CHECK(call);
	call=false;{QObject parent;AnalyzeReposts(QStringLiteral("@name."),&parent,{},[&](RepostError,RepostSummary){call=true;});}QCoreApplication::processEvents();CHECK(!call);
}

void CheckIndex() {
	// Exact 16-row PGC2 fixture from CheckPawlyGramClips.sh in the iOS fork.
	const auto bytes = QByteArray::fromBase64("UEdDMgIAOABlAAAAAAAAAEnSx14BAAAAEAAAAN0AAAC2cYGws/ynOYDzCiZoKYqFEUlT4nMhquTYRxXDGl+7eFt7ImlkIjoxLCJraW5kIjoiVGhlbWUiLCJuYW1lIjoiVG9waWMxIiwibmVlZHMiOltdLCJwYXJlbnRzIjpbXSwidGllciI6Mn0seyJpZCI6Miwia2luZCI6IlRoZW1lIiwibmFtZSI6IlRvcGljMiIsIm5lZWRzIjpbXSwicGFyZW50cyI6WzFdLCJ0aWVyIjoyfSx7ImlkIjozLCJraW5kIjoiVGhlbWUiLCJuYW1lIjoiVG9waWMzIiwibmVlZHMiOltdLCJwYXJlbnRzIjpbXSwidGllciI6Mn1dAQAAAAEAWqxSz05lAgAAAAAAAAABAAAAAAAAAAIAAAAAAAAAAAAAAAAAAAAPAICH7GU1AQACOEoCAAAAAgBarFLPTmUDAAAAAAAAAAIAAAAAAAAAAwAAAAAAAAAAAAAAAAAAAA8AgIfsZTUBAAI4SgMAAAADAFqsUs9OZQQAAAAAAAAAAwAAAAAAAAACAAAAAAAAAAAAAAAAAAAADwCAh+xlNQEAAjhKBAAAAAQAWqxSz05lBQAAAAAAAAAEAAAAAAAAAAMAAAAAAAAAAAAAAAAAAAAPAICH7GU1AQACOEoFAAAABQBarFLPTmUGAAAAAAAAAAUAAAAAAAAAAgAAAAAAAAAAAAAAAAAAAA8AgIfsZTUBAAI4SgYAAAAGAFqsUs9OZQcAAAAAAAAABgAAAAAAAAADAAAAAAAAAAAAAAAAAAAADwCAh+xlNQEAAjhKBwAAAAcAWqxSz05lAQAAAAAAAAAHAAAAAAAAAAIAAAAAAAAAAAAAAAAAAAAPAICH7GU1AQACOEoIAAAACABarFLPTmUCAAAAAAAAAAgAAAAAAAAAAwAAAAAAAAAAAAAAAAAAAA8AgIfsZTUBAAI4SgkAAAAJAFqsUs9OZQMAAAAAAAAACQAAAAAAAAACAAAAAAAAAAAAAAAAAAAADwCAh+xlNQEAAjhKCgAAAAoAWqxSz05lBAAAAAAAAAAKAAAAAAAAAAMAAAAAAAAAAAAAAAAAAAAPAICH7GU1AQACOEoLAAAACwBarFLPTmUFAAAAAAAAAAsAAAAAAAAAAgAAAAAAAAAAAAAAAAAAAA8AgIfsZTUBAAI4SgwAAAAMAFqsUs9OZQYAAAAAAAAADAAAAAAAAAADAAAAAAAAAAAAAAAAAAAADwCAh+xlNQEAAjhKDQAAAA0AWqxSz05lBwAAAAAAAAANAAAAAAAAAAIAAAAAAAAAAAAAAAAAAAAPAICH7GU1AQACOEoOAAAADgBarFLPTmUBAAAAAAAAAA4AAAAAAAAAAwAAAAAAAAAAAAAAAAAAAA8AgIfsZTUBAAI4Sg8AAAAPAFqsUs9OZQIAAAAAAAAADwAAAAAAAAACAAAAAAAAAAAAAAAAAAAADwCAh+xlNQEAAjhKEAAAABAAWqxSz05lAwAAAAAAAAAQAAAAAAAAAAMAAAAAAAAAAAAAAAAAAAAPAICH7GU1AQACOEo=");
	const auto s = ReadSnapshot(bytes,kSourceChannel,100);
	CHECK(s && s->rows.size() == 16 && s->tags.size() == 3 && s->revision == 101 && s->latestDay == 19000);
	CHECK(s->rows[0].tiktokId == 7300000000000000001ULL && s->rows.back().mid == 16);
	CHECK(s->byTikTokId.at(s->rows.back().tiktokId) == 15);
	CHECK(!ReadSnapshot(bytes,kIndexChannel,100));
	CHECK(!ReadSnapshot(bytes,kSourceChannel,101));
	for (qsizetype i = 0; i != bytes.size(); ++i) {
		auto damaged = bytes;
		damaged[i] ^= 1;
		CHECK(!ReadSnapshot(damaged,kSourceChannel,0));
	}
	const auto offset = 64 + qFromLittleEndian<quint32>(bytes.constData()+28);
	for (const auto delta : {4, 28, 51, 52, 53}) {
		auto malformed = bytes;
		if (delta == 4) qToLittleEndian<quint64>(3,malformed.data()+offset+delta);
		else malformed[offset+delta] = char(255);
		CHECK(!ReadSnapshot(Seal(malformed),kSourceChannel,0));
	}
	auto duplicate = bytes;
	duplicate.replace(offset+56+4,8,bytes.mid(offset+4,8));
	CHECK(!ReadSnapshot(Seal(duplicate),kSourceChannel,0));
	auto gap = bytes;
	gap[offset+28] = 0;
	gap[offset+30] = 1;
	CHECK(!ReadSnapshot(Seal(gap),kSourceChannel,0));
	auto cycle = bytes;
	cycle.replace("\"parents\":[1]", "\"parents\":[2]");
	CHECK(!ReadSnapshot(Seal(cycle),kSourceChannel,0));

	const auto dir = QByteArray("{\"revision\":201,\"sponsors\":[42],\"parts\":[{\"bucket\":0,\"mid\":88,\"revision\":101,\"size\":")
		+ QByteArray::number(bytes.size()) + ",\"digest\":\""+Sha(bytes)+"\",\"first\":1,\"last\":16,\"count\":16,\"day\":19000,\"topics\":[2,3]}]}";
	const auto caption = QStringLiteral("PawlyGramManifest\n{\"schema\":3,\"revision\":201,\"source\":5885121097,\"enabled\":true,\"reason\":\"\",\"version\":\"13.5\",\"build\":3783,\"days\":7,\"sha256\":\"%1\"}").arg(QString::fromLatin1(Sha(dir)));
	const auto c = ReadControl(caption);
	CHECK(c && c->matches(c,QString()) && !c->requiresUpdate(100) && c->toleratesInterruption(22,3783));
	CHECK(!c->toleratesInterruption(180,3783) && !c->toleratesInterruption(-1,3783));
	const auto catalog = ReadDirectory(dir,*c,89);
	CHECK(catalog && catalog->sponsors == std::vector<int64_t>({42}) && catalog->parts.size() == 1);
	CHECK(ReadPart(bytes,catalog->parts.front()).has_value());
	CHECK(!ReadDirectory(dir,*c,88));
	CHECK(!ReadDirectory(dir+" ",*c,89));
	auto off = *c; off.enabled = false;
	CHECK(!ReadDirectory(dir,off,89) && !off.toleratesInterruption(1,3783) && !c->matches(off,QString()));
	const auto v4 = QByteArrayLiteral(R"pg({"schema":4,"revision":250,"source":5885121097,"enabled":true,"reason":"","version":"13.5","build":3784,"days":90,"mandatory":true,"subjects":[{"id":999,"name":"Cars","keywords":["cars"],"custom":true}],"parts":[]})pg");
	const auto filename = QStringLiteral("PawlyGramManifest-250-%1.json").arg(QString::fromLatin1(Sha(v4)));
	const auto v = ReadControlDocument(v4,filename);
	CHECK(v && v->requiresUpdate(3783) && !v->requiresUpdate(3784) && !v->requiresUpdate(0));
	CHECK(!ReadControlDocument(v4,filename+QStringLiteral(".old")) && !ReadControlDocument(v4+" ",filename));
	CHECK(ReadDirectory(v4,*v,100)->subjects[0].id == 999);
	auto wrapped = *v; wrapped.schema = 3; wrapped.sha256 = QString::fromLatin1(Sha(v4));
	CHECK(ReadDirectory(v4,wrapped,100));
	++wrapped.build;
	CHECK(!ReadDirectory(v4,wrapped,100));
}
} // namespace

int main(int argc, char **argv) {
	QCoreApplication app(argc,argv);
	CheckMetadata();
	CheckIndex();
	CheckTopics();
	CheckInterests();
	std::printf("%d public metadata, PGC2, topics, review and interests checks passed\n",Checks);
}



