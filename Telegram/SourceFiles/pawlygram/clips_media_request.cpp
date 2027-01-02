// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_media_request.h"
#include "pawlygram/clips_domain.h"

#include <algorithm>
#include <utility>
#include <QtCore/QRegularExpression>
#include <QtCore/QTimer>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>

namespace Pawlygram::Clips {
namespace {

class Request final : public QObject {
public:
	Request(QNetworkAccessManager *network, QObject *context,
			std::optional<ByteSpan> range, qint64 limit,
			QByteArray validator, std::function<void(MediaBytes)> done)
	: QObject(context)
	, _network(network)
	, _range(range)
	, _limit(limit)
	, _validator(std::move(validator))
	, _done(std::move(done)) {
	}
	void get(const QUrl &url) {
		if (!IsMediaUrl(url) || ++_hops > 7 || _limit <= 0
			|| (_range && (_range->offset < 0 || _range->length < 1
				|| _range->offset > 1024LL * 1024 * 1024
				|| _range->length > 1024 * 1024))) {
			finish({});
			return;
		}
		auto request = QNetworkRequest(url);
		request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
			QNetworkRequest::ManualRedirectPolicy);
		request.setAttribute(QNetworkRequest::CookieLoadControlAttribute,
			QNetworkRequest::Manual);
		request.setAttribute(QNetworkRequest::CookieSaveControlAttribute,
			QNetworkRequest::Manual);
		request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,
			QNetworkRequest::Manual);
		// Range retention is handled exclusively by the current account's bounded memory store.
		request.setAttribute(QNetworkRequest::CacheLoadControlAttribute,
			QNetworkRequest::AlwaysNetwork);
		request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
		request.setTransferTimeout(20000);
		request.setRawHeader("Accept-Encoding", "identity");
		request.setRawHeader("Referer", "https://www.tiktok.com/");
		if (_range) {
			request.setRawHeader("Range", "bytes=" + QByteArray::number(_range->offset)
				+ "-" + QByteArray::number(_range->offset + _range->length - 1));
			if (!_validator.isEmpty()) {
				request.setRawHeader("If-Range", _validator);
			}
		}
		const auto reply = _network->get(request);
		// Network manager, not this request, creates the reply. Reparent it so
		// tab/clip/slide cancellation stops every transfer and queued signal.
		reply->setParent(this);
		reply->setReadBufferSize(128 * 1024);
		auto drain = [=, this] {
			while (!_overflow && reply->bytesAvailable() > 0) {
				const auto room = _limit - _bytes.size();
				if (room <= 0) {
					_overflow = true;
					reply->abort();
					break;
				}
				const auto bytes = reply->read(std::min<qint64>(room, 64 * 1024));
				if (bytes.isEmpty()) break;
				_bytes.append(bytes);
			}
		};
		connect(reply, &QIODevice::readyRead, this, drain);
		connect(reply, &QNetworkReply::finished, this, [=, this] {
			if (!_done) return;
			drain();
			if (!_done) return;
			const auto code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
			const auto target = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
			if (!_overflow && code >= 300 && code < 400 && !target.isEmpty()) {
				const auto next = url.resolved(target);
				reply->deleteLater();
				_bytes.clear();
				get(next);
				return;
			}
			if (_overflow || reply->error() != QNetworkReply::NoError
				|| _bytes.isEmpty() || (code != 200 && code != 206)) {
				finish({});
				return;
			}
			const auto validator = reply->rawHeader("ETag");
			qint64 size = 0;
			if (code == 206) {
				static const auto pattern = QRegularExpression(
					QStringLiteral("^bytes ([0-9]{1,12})-([0-9]{1,12})/([0-9]{1,12})$"));
				const auto match = pattern.match(QString::fromLatin1(reply->rawHeader("Content-Range").trimmed()));
				const auto start = match.captured(1).toLongLong();
				const auto last = match.captured(2).toLongLong();
				size = match.captured(3).toLongLong();
				if (!_range || !match.hasMatch() || size < 1 || size > 1024LL * 1024 * 1024
					|| start != _range->offset || start >= size
					|| last != std::min(start + _range->length, size) - 1
					|| _bytes.size() != last - start + 1
					|| (!_validator.isEmpty() && !validator.isEmpty() && validator != _validator)) {
					finish({});
					return;
				}
			} else if ((_range && _range->offset > 0) || !_validator.isEmpty()) {
				finish({});
				return;
			}
			finish({ std::move(_bytes), size, url,
				validator.startsWith("W/") ? QByteArray() : validator,
				reply->rawHeader("Content-Type").split(';').value(0).trimmed().toLower(),
				reply->rawHeader("Cache-Control").toLower().contains("no-store") });
		});
	}

private:
	void finish(MediaBytes result) {
		auto done = std::move(_done);
		if (!done) return;
		QTimer::singleShot(0, this, [this, done = std::move(done), result = std::move(result)]() mutable {
			// A consumer may synchronously destroy the clip (and this reply).
			// Never invoke it inside QNetworkReply::readyRead/finished.
			deleteLater();
			done(std::move(result));
		});
	}
	QNetworkAccessManager *const _network;
	const std::optional<ByteSpan> _range;
	const qint64 _limit;
	const QByteArray _validator;
	std::function<void(MediaBytes)> _done;
	QByteArray _bytes;
	int _hops = 0;
	bool _overflow = false;
};

} // namespace

void FetchMedia(QNetworkAccessManager *manager, QObject *lifetime, QUrl url,
		std::optional<ByteSpan> range, qint64 limit, QByteArray validator,
		std::function<void(MediaBytes)> done) {
	auto request = new Request(manager, lifetime, range, limit,
		std::move(validator), std::move(done));
	// Start outside the caller's mutation stack, including validation failure.
	QTimer::singleShot(0, request, [=] { request->get(url); });
}

} // namespace Pawlygram::Clips

