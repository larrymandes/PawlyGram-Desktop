// Exercises the actual byte-range reader with fake HTTP replies, no external
// service, media, account or credentials. See LICENSE.
#include "pawlygram/clips_media_request.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QEventLoop>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <cassert>
#include <cstring>

using namespace Pawlygram::Clips;
namespace {
const auto kUrl = QUrl(QStringLiteral("https://v1.tiktokcdn.com/example"));
struct Answer {
	int code;
	QByteArray bytes, span, etag;
	QUrl next;
};
class Reply final : public QNetworkReply {
public:
	Reply(QNetworkRequest request, Answer answer, QObject *parent)
	: QNetworkReply(parent), _data(std::move(answer.bytes)) {
		setRequest(request); setUrl(request.url());
		setAttribute(QNetworkRequest::HttpStatusCodeAttribute, answer.code);
		if (!answer.next.isEmpty()) setAttribute(QNetworkRequest::RedirectionTargetAttribute, answer.next);
		if (!answer.span.isEmpty()) setRawHeader("Content-Range", answer.span);
		if (!answer.etag.isEmpty()) setRawHeader("ETag", answer.etag);
		open(QIODevice::ReadOnly);
		QTimer::singleShot(0, this, [=, this] {
			Q_EMIT readyRead();
			if (!isFinished()) { setFinished(true); Q_EMIT finished(); }
		});
	}
	void abort() override {
		if (isFinished()) return;
		setError(OperationCanceledError, QStringLiteral("cancelled"));
		setFinished(true); Q_EMIT finished();
	}
	qint64 bytesAvailable() const override {
		return _data.size() - _offset + QNetworkReply::bytesAvailable();
	}
private:
	qint64 readData(char *out, qint64 size) override {
		const auto n = std::min<qint64>(_data.size() - _offset, size);
		if (n > 0) std::memcpy(out, _data.constData() + _offset, n);
		_offset += n;
		return n ? n : -1;
	}
	QByteArray _data; qint64 _offset = 0;
};
class Network final : public QNetworkAccessManager {
public:
	QList<Answer> pending;
	QList<QNetworkRequest> sent;
private:
	QNetworkReply *createRequest(Operation, const QNetworkRequest &request, QIODevice *) override {
		sent.push_back(request);
		assert(!pending.isEmpty());
		return new Reply(request, pending.takeFirst(), this);
	}
};
MediaBytes run(Network &net, QList<Answer> answers, std::optional<ByteSpan> span,
		qint64 limit = 32, QByteArray tag = {}, QUrl url = kUrl) {
	net.pending = std::move(answers); net.sent.clear();
	QObject context; QEventLoop loop;
	MediaBytes result; int calls = 0;
	FetchMedia(&net, &context, url, span, limit, tag, [&](MediaBytes v) {
		++calls; result = std::move(v); loop.quit();
	});
	QTimer::singleShot(3000, &loop, &QEventLoop::quit);
	loop.exec(); assert(calls == 1); return result;
}
}
int main(int argc, char **argv) {
	QCoreApplication app(argc, argv); Network net;
	const auto one = run(net, {{206,"abcd","bytes 0-3/10","tag",{}}}, ByteSpan{0,4});
	assert(one.data == "abcd" && one.total == 10 && one.validator == "tag");
	assert(net.sent.size() == 1 && net.sent[0].rawHeader("Range") == "bytes=0-3");
	assert(net.sent[0].attribute(QNetworkRequest::CookieLoadControlAttribute).toInt() == int(QNetworkRequest::Manual));
	assert(net.sent[0].attribute(QNetworkRequest::CookieSaveControlAttribute).toInt() == int(QNetworkRequest::Manual));
	assert(net.sent[0].attribute(QNetworkRequest::RedirectPolicyAttribute).toInt() == int(QNetworkRequest::ManualRedirectPolicy));
	assert(run(net, {{206,"yz","bytes 8-9/10","tag",{}}}, ByteSpan{8,4},4,"tag").data == "yz");
	assert(net.sent[0].rawHeader("If-Range") == "tag");
	assert(run(net, {{206,"abcd","bytes 0-3/10","W/tag",{}}}, ByteSpan{0,4}).validator.isEmpty());
	assert(run(net, {{200,"whole",{},{},{}}}, ByteSpan{0,4}).data == "whole");
	assert(run(net, {{200,"whole",{},{},{}}}, std::nullopt).data == "whole");
	assert(run(net, {{200,"whole",{},{},{}}}, ByteSpan{4,4}).data.isEmpty());
	assert(run(net, {{206,"abcd","bytes 0-3/10","other",{}}}, ByteSpan{0,4},4,"tag").data.isEmpty());
	assert(run(net, {{206,"abc","bytes 0-3/10",{}, {}}}, ByteSpan{0,4}).data.isEmpty());
	assert(run(net, {{206,"abcd","bytes 1-4/10",{}, {}}}, ByteSpan{0,4}).data.isEmpty());
	assert(run(net, {{206,"abcd","bytes 0-3/2",{}, {}}}, ByteSpan{0,4}).data.isEmpty());
	assert(run(net, {{206,"abcd","bytes 0-3/*",{}, {}}}, ByteSpan{0,4}).data.isEmpty());
	assert(run(net, {{206,"abcd","bytes 0-3/99999999999",{}, {}}}, ByteSpan{0,4}).data.isEmpty());
	assert(run(net, {{200,QByteArray(45,'X'),{}, {},{}}}, std::nullopt,4).data.isEmpty());
	assert(run(net, {{302,{},{},{},QUrl(QStringLiteral("/b"))},{200,"ok",{},{},{}}}, std::nullopt).data == "ok");
	assert(net.sent.size()==2 && net.sent.back().url().path()==QStringLiteral("/b"));
	assert(run(net, {{302,{},{},{},QUrl(QStringLiteral("https://example.net/escape"))}}, std::nullopt).data.isEmpty());
	assert(net.sent.size()==1);
	assert(run(net, {{302,{},{},{},QUrl(QStringLiteral("http://v1.tiktokcdn.com/down"))}}, std::nullopt).data.isEmpty());
	assert(net.sent.size()==1);
	assert(run(net, {}, ByteSpan{0,0}).data.isEmpty() && net.sent.isEmpty());
	assert(run(net, {}, std::nullopt, 32, {}, QUrl(QStringLiteral("https://tiktok.com.evil.example.com/b"))).data.isEmpty() && net.sent.isEmpty());
	net.sent.clear();
	auto *context = new QObject(); int calls = 0;
	FetchMedia(&net, context, kUrl, {}, 32, {}, [&](MediaBytes) { ++calls; });
	delete context;
	QCoreApplication::processEvents();
	assert(!calls && net.sent.isEmpty());
}
