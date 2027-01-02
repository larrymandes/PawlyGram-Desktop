// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QUrl>
#include <functional>
#include <optional>

class QObject;
class QNetworkAccessManager;

namespace Pawlygram::Clips {

struct ByteSpan {
	qint64 offset = 0;
	qint64 length = 0;
};

struct MediaBytes {
	QByteArray data;
	// Nonzero only for a valid partial response. A whole-file fallback
	// (server ignored Range) is caller-opt-in and never an arbitrary slice.
	qint64 total = 0;
	QUrl finalUrl;
	QByteArray validator;
	QByteArray mime;
	bool noStore = false;
};

void FetchMedia(
	QNetworkAccessManager *manager,
	QObject *lifetime,
	QUrl url,
	std::optional<ByteSpan> range,
	qint64 limit,
	QByteArray validator,
	std::function<void(MediaBytes)> done);

} // namespace Pawlygram::Clips

