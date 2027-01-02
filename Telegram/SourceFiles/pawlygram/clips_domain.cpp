// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_domain.h"

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>
#include <QtCore/QSet>
#include <QtCore/QTimer>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

#include <algorithm>
#include <limits>
#include <utility>

namespace Pawlygram::Clips {
namespace {

const QRegularExpression &PostPath() {
	static const QRegularExpression re(QStringLiteral(R"(\A/@[a-zA-Z0-9_.]{1,64}/(?:photo|video)/[0-9]{12,24}\z)"));
	return re;
}

const QRegularExpression &SharePattern() {
	static const QRegularExpression re(QStringLiteral(R"pg((?i)(?<![\p{L}\p{N}_:/])https://(?:(?:www|m|vm|vt)\.)?tiktok\.com/(?:@[a-z0-9_.]{1,64}/(?:video|photo)/[0-9]{12,24}/?|(?:t/)?[a-z0-9_-]{4,64}/?)(?:[?#][^\s<>"«»]*)?(?![a-z0-9_/-]))pg"));
	return re;
}

QJsonValue Field(const QJsonObject &obj, std::initializer_list<const char*> keys) {
	for (const auto key : keys) {
		const auto v = obj.value(QLatin1String(key));
		if (!v.isUndefined() && !v.isNull()) return v;
	}
	return {};
}

std::optional<qint64> Integer(const QJsonValue &v) {
	if (v.isDouble()) {
		constexpr auto Invalid = std::numeric_limits<qint64>::min();
		const auto n = v.toInteger(Invalid);
		return n == Invalid ? std::nullopt : std::optional<qint64>(n);
	}
	if (!v.isString()) return {};
	bool ok = false;
	const auto n = v.toString().toLongLong(&ok);
	return ok ? std::optional<qint64>(n) : std::nullopt;
}

QString Id(const QJsonValue &v) {
	if (v.isString()) return v.toString();
	const auto n = Integer(v);
	return n ? QString::number(*n) : QString();
}

bool CleanHttps(const QUrl &url) {
	const auto authority = url.authority(QUrl::FullyEncoded);
	return url.isValid() && url.scheme() == QStringLiteral("https")
		&& !authority.contains(QLatin1Char('@')) && !authority.contains(QLatin1Char(':'))
		&& !url.host().isEmpty();
}

QUrl Media(const QJsonValue &v) {
	if (!v.isString()) return {};
	const auto url = QUrl(v.toString(), QUrl::StrictMode);
	return IsMediaUrl(url) ? url : QUrl();
}

QUrl Progressive(const QJsonValue &v) {
	auto direct = Media(v);
	if (!direct.isEmpty() && !direct.path().endsWith(QStringLiteral(".m3u8"), Qt::CaseInsensitive)) {
		return direct;
	}
	for (const auto key : {"UrlList", "urlList", "url_list", "URLList"}) {
		for (const auto entry : v.toObject().value(QLatin1String(key)).toArray()) {
			if (!entry.isString()) continue;
			auto url = Progressive(entry);
			if (!url.isEmpty()) return url;
		}
	}
	return {};
}

void Append(QList<QUrl> &out, const QUrl &url) {
	if (!url.isEmpty() && !out.contains(url)) out.push_back(url);
}

QUrl SlideMotion(const QJsonObject &image) {
	for (const auto key : {"video", "livePhoto", "livePhotoVideo", "livePhotoVideoURL",
			"videoURL", "videoUrl", "livePhotoUrl", "livePhotoURL", "live_photo_video"}) {
		const auto raw = image.value(QLatin1String(key));
		auto result = Progressive(raw);
		if (!result.isEmpty()) return result;
		for (const auto child : {"playAddr","PlayAddr","play_addr","videoURL","videoUrl","playUrl"}) {
			result = Progressive(raw.toObject().value(QLatin1String(child)));
			if (!result.isEmpty()) return result;
		}
	}
	return {};
}

void Streams(Clip &clip, const QJsonObject &video) {
	struct Candidate { qint64 side; qint64 rate; QList<QUrl> urls; bool avc; };
	QList<Candidate> options;
	const auto dimension = [](const QJsonObject &o) {
		return std::min(Integer(Field(o, {"Width","width"})).value_or(0),
			Integer(Field(o, {"Height","height"})).value_or(0));
	};
	if (!clip.original.isEmpty()) {
		options.push_back({dimension(video), Integer(Field(video, {"bitrate","bitRate"})).value_or(0), {clip.original}, true});
	}
	const auto renditions = Field(video, {"bitrateInfo","bitrate_info"}).toArray();
	for (qsizetype i = 0; i < std::min<qsizetype>(32, renditions.size()); ++i) {
		const auto item = renditions[i].toObject();
		const auto raw = Field(item, {"PlayAddr","playAddr","play_addr"});
		const auto info = raw.toObject();
		const auto key = Field(info, {"UrlKey"}).toString().toLower();
		const auto codec = Field(item, {"CodecType","codecType","codec_type"}).toString(
			key.contains(QStringLiteral("bytevc1")) ? QStringLiteral("hevc") : QStringLiteral("h264")).toLower();
		static const QStringList Avc = {QStringLiteral("h264"),QStringLiteral("avc1"),QStringLiteral("avc"),QStringLiteral("h.264")};
		static const QStringList Hevc = {QStringLiteral("h265"),QStringLiteral("h.265"),QStringLiteral("h265_hvc1"),QStringLiteral("hevc"),QStringLiteral("hvc1"),QStringLiteral("bytevc1"),QStringLiteral("hev1")};
		const auto avc = Avc.contains(codec);
		const auto first = Progressive(raw);
		if (first.isEmpty() || (!avc && !Hevc.contains(codec)) || key.contains(QStringLiteral("bytevc2")) || key.contains(QStringLiteral("av01"))) continue;
		auto side = dimension(info);
		if (!side) side = dimension(item);
		if (!side) {
			static const QRegularExpression re(QStringLiteral(R"((?:^|_)([0-9]+)p(?:_|$))"));
			side = re.match(key).captured(1).toLongLong();
		}
		if (!avc && side <= 0) continue;
		const auto all = Field(info, {"UrlList","urlList","url_list","URLList"}).toArray();
		QList<QUrl> urls = {first};
		for (qsizetype j = 0; j < std::min<qsizetype>(4, all.size()); ++j) {
			const auto backup = Progressive(all[j]);
			if (!backup.isEmpty() && backup.host() != first.host()) { urls.push_back(backup); break; }
		}
		options.push_back({side, Integer(Field(item, {"Bitrate","bitRate","bit_rate","bitrate"})).value_or(0), urls, avc});
	}
	std::stable_sort(options.begin(), options.end(), [](const Candidate &a, const Candidate &b) {
		return a.side == b.side ? a.rate > b.rate : a.side > b.side;
	});
	qint64 target = 0;
	bool sizedOriginal = false;
	for (const auto &c : options) {
		for (const auto &u : c.urls) Append(clip.streams, u);
		if (c.side > 0) {
			if (target == 0 || target >= 720) target = c.side;
			if (c.urls.contains(clip.original)) sizedOriginal = true;
		}
	}
	if ((!target || target >= 720) && !clip.original.isEmpty() && !sizedOriginal) {
		clip.standard = {clip.original};
		for (const auto &c : options) {
			if (c.urls.size() < 2 || !c.urls.contains(clip.original)) continue;
			for (const auto &url : c.urls) Append(clip.standard, url);
			break;
		}
	} else if (target > 0) {
		int best = -1;
		for (const auto &c : options) {
			const auto score = c.avc ? (c.urls.size() > 1 ? 2 : 1) : 0;
			if (c.side == target && score > best) { best = score; clip.standard = c.urls; }
		}
	} else if (!options.isEmpty()) {
		clip.standard = options.front().urls;
		for (const auto &c : options) if (c.rate > 0) clip.standard = c.urls;
	}
}

bool Rejected(const QJsonObject &post) {
	return Field(post, {"isAd"}).toBool() || Field(post, {"isProhibited"}).toBool()
		|| Field(post, {"privateItem"}).toBool() || Field(Field(post, {"author"}).toObject(), {"isEmbedBanned"}).toBool();
}

std::optional<Clip> FromPost(const QJsonObject &post) {
	Clip c;
	const auto author = Field(post, {"author"}).toObject();
	c.id = Id(Field(post, {"id"}));
	c.handle = Field(author, {"uniqueId"}).toString();
	static const QRegularExpression ValidId(QStringLiteral(R"(\A[0-9]{12,24}\z)"));
	static const QRegularExpression ValidHandle(QStringLiteral(R"(\A[a-zA-Z0-9_.]{1,64}\z)"));
	if (!ValidId.match(c.id).hasMatch() || !ValidHandle.match(c.handle).hasMatch() || Rejected(post)) return {};
	c.canSave = !Field(post, {"downloadOff"}).toBool() && Field(Field(post, {"itemControl"}).toObject(), {"canDownload"}).toBool(true)
		&& !Field(post, {"secret"}).toBool() && !Field(author, {"privateAccount"}).toBool();
	const auto music = Field(post, {"music"}).toObject();
	const auto gallery = Field(post, {"imagePost"});
	if (gallery.isObject()) {
		const auto images = Field(gallery.toObject(), {"images"}).toArray();
		if (images.isEmpty() || images.size() > 100) return {};
		for (const auto entry : images) {
			const auto image = entry.toObject();
			const auto url = Progressive(Field(image, {"imageURL","imageUrl","image_url"}));
			if (url.isEmpty()) return {};
			c.photos.push_back(url);
			c.motion.push_back(SlideMotion(image));
		}
		c.media = c.cover = c.photos.front();
		c.audio = Media(Field(music, {"playUrl"}));
		if (c.audio.isEmpty()) c.audio = Media(Field(music, {"playUrlV2"}));
	} else {
		const auto video = Field(post, {"video"}).toObject();
		const auto w = Integer(Field(video, {"width","Width"})).value_or(0);
		const auto h = Integer(Field(video, {"height","Height"})).value_or(0);
		if (w > 0 && h > 0 && w <= 32768 && h <= 32768) c.sourceSize = QSize(int(w), int(h));
		c.original = Progressive(Field(video, {"playAddr","play_addr","PlayAddr"}));
		Streams(c, video);
		c.media = c.original.isEmpty() ? c.streams.value(0) : c.original;
		if (c.media.isEmpty()) return {};
		for (const auto key : {"cover", "originCover", "origin_cover", "Cover"}) {
			c.cover = Progressive(video.value(QLatin1String(key)));
			if (!c.cover.isEmpty()) break;
		}
	}
	c.link = QUrl(QStringLiteral("https://www.tiktok.com/@%1/%2/%3").arg(c.handle,
		c.photos.isEmpty() ? QStringLiteral("video") : QStringLiteral("photo"), c.id));
	c.verified = Field(author, {"verified"}).toBool();
	c.author = Field(author, {"nickname"}).toString(c.handle);
	c.caption = Field(post, {"desc"}).toString();
	c.musicId = Id(Field(music, {"id"}));
	if (c.musicId == QStringLiteral("0")) c.musicId.clear();
	c.musicTitle = Field(music, {"title"}).toString().trimmed().left(120);
	c.musicArtist = Field(music, {"authorName"}).toString().trimmed().left(120);
	if (c.musicArtist.isEmpty()) c.musicArtist = Field(music, {"author"}).toString().trimmed().left(120);
	c.musicCover = Progressive(Field(music, {"coverThumb"}));
	if (c.musicCover.isEmpty()) c.musicCover = Progressive(Field(music, {"coverMedium"}));
	c.avatar = Media(Field(author, {"avatarThumb"}));
	if (c.avatar.host().endsWith(QStringLiteral(".tiktok.com"))) c.avatar.clear();
	c.followers = Integer(Field(Field(post, {"authorStats"}).toObject(), {"followerCount"}));
	const auto stats = Field(post, {"stats"}).toObject();
	const auto stats2 = Field(post, {"statsV2"}).toObject();
	const auto count = [&](const char *key) {
		auto v = Integer(stats.value(QLatin1String(key)));
		return v ? v : Integer(stats2.value(QLatin1String(key)));
	};
	c.views = count("playCount");
	c.counts = {count("diggCount"),count("commentCount"),count("shareCount")};
	c.posted = Integer(Field(post, {"createTime"}));
	if (c.posted && *c.posted <= 0) c.posted.reset();
	return c;
}

Page Read(const QByteArray &bytes, const QString &id, QList<QUrl> *covers) {
	Page result;
	if (bytes.size() > kMaxPageBytes || !bytes.isValidUtf8()) {
		result.issue = QStringLiteral("неверный размер или кодировка");
		return result;
	}
	const auto html = QString::fromUtf8(bytes);
	const auto script = [&](const QString &name) {
		const QRegularExpression tag(QStringLiteral(R"pg(<script\b[^>]*\sid\s*=\s*["']%1["'][^>]*>)pg").arg(name),
			QRegularExpression::CaseInsensitiveOption);
		const auto start = tag.match(html);
		if (!start.hasMatch()) return QJsonObject();
		const auto end = html.indexOf(QStringLiteral("</script>"), start.capturedEnd(), Qt::CaseInsensitive);
		if (end < 0) return QJsonObject();
		return QJsonDocument::fromJson(html.mid(start.capturedEnd(), end-start.capturedEnd()).toUtf8()).object();
	};
	const auto match = [&](const QJsonObject &post) {
		if ((!id.isEmpty() && Id(Field(post, {"id"})) != id) || post.isEmpty()) return false;
		if (covers && !Rejected(post) && !Field(post, {"secret"}).toBool()
			&& !Field(Field(post, {"author"}).toObject(), {"privateAccount"}).toBool()) {
			const auto add = [&](const QJsonValue &v) {
				if (covers->size() < 3) Append(*covers, Progressive(v));
			};
			const auto video = Field(post, {"video"}).toObject();
			for (const auto key : {"cover","originCover","origin_cover","Cover","OriginCover"}) add(video.value(QLatin1String(key)));
			const auto gallery = Field(post, {"imagePost"}).toObject();
			add(Field(gallery, {"cover"}));
			const auto images = Field(gallery, {"images"}).toArray();
			if (!images.isEmpty()) add(Field(images.first().toObject(), {"imageURL","imageUrl","image_url"}));
		}
		if (auto clip = FromPost(post)) {
			result.clips.push_back(std::move(*clip));
			return true;
		}
		result.issue = QStringLiteral("публикация недоступна или нет подходящего медиа");
		return false;
	};
	const auto universal = script(QStringLiteral("__UNIVERSAL_DATA_FOR_REHYDRATION__"));
	const auto scope = Field(universal, {"__DEFAULT_SCOPE__"});
	result.issue = QStringLiteral("нет данных о публикации");
	if (scope.isObject()) {
		result.issue = QStringLiteral("нет нужной записи");
		for (const auto key : {"webapp.video-detail","webapp.reflow.video.detail","webapp.photo-detail"}) {
			const auto detail = scope.toObject().value(QLatin1String(key)).toObject();
			const auto code = Field(detail, {"statusCode"});
			if (code.isDouble() && code.toInt()) {
				result.providerCode = code.toInt();
				result.issue = QStringLiteral("код TikTok %1").arg(*result.providerCode);
			}
			const auto info = Field(detail, {"itemInfo"}).isObject() ? Field(detail, {"itemInfo"}).toObject() : detail;
			if (match(Field(info, {"itemStruct"}).toObject())) break;
		}
		if (result.clips.isEmpty()) {
			const auto feed = Field(scope.toObject(), {"webapp.foryou.video"}).toObject();
			for (const auto entry : Field(feed, {"itemList"}).toArray()) match(entry.toObject());
		}
	}
	if (!id.isEmpty() && result.clips.isEmpty()) {
		const auto state = script(QStringLiteral("SIGI_STATE"));
		auto item = Field(state, {"ItemModule"}).toObject().value(id).toObject();
		const auto author = Field(item, {"author"});
		if (author.isString()) {
			const auto user = Field(Field(state, {"UserModule"}).toObject(), {"users"}).toObject().value(author.toString());
			if (user.isObject()) item.insert(QStringLiteral("author"), user);
		}
		match(item);
	}
	if (!result.clips.isEmpty()) { result.issue.clear(); result.providerCode.reset(); }
	return result;
}

} // namespace

QUrl CanonicalPost(const QString &text) {
	auto url = QUrl(text, QUrl::StrictMode);
	if (!CleanHttps(url)) return {};
	const auto host = url.host();
	auto path = url.path();
	if (path.endsWith(QLatin1Char('/')) && PostPath().match(path.chopped(1)).hasMatch()) {
		path.chop(1);
		url.setPath(path);
	}
	static const QRegularExpression Short(QStringLiteral(R"(\A/[a-zA-Z0-9_-]{4,64}/?\z)"));
	static const QRegularExpression WwwShort(QStringLiteral(R"(\A/t/[a-zA-Z0-9_-]{4,64}/?\z)"));
	if ((host == QStringLiteral("www.tiktok.com") || host == QStringLiteral("m.tiktok.com") || host == QStringLiteral("tiktok.com"))
		&& PostPath().match(path).hasMatch()) {
		url.setHost(QStringLiteral("www.tiktok.com"));
	} else if (host == QStringLiteral("vm.tiktok.com") || host == QStringLiteral("vt.tiktok.com")) {
		if (!Short.match(path).hasMatch()) return {};
	} else if (host != QStringLiteral("www.tiktok.com") || !WwwShort.match(path).hasMatch()) {
		return {};
	}
	url.setQuery(QString());
	url.setFragment(QString());
	return url;
}

QUrl FirstPost(const QString &text) {
	auto matches = SharePattern().globalMatch(text);
	while (matches.hasNext()) {
		const auto url = CanonicalPost(matches.next().captured());
		if (!url.isEmpty()) return url;
	}
	return {};
}

QString ShareNote(const QString &text) {
	QString stripped;
	qsizetype end = 0;
	auto matches = SharePattern().globalMatch(text);
	while (matches.hasNext()) {
		const auto match = matches.next();
		if (CanonicalPost(match.captured()).isEmpty()) continue;
		stripped += text.mid(end, match.capturedStart()-end);
		end = match.capturedEnd();
	}
	if (!end) return {};
	stripped += text.mid(end);
	QStringList lines;
	static const QRegularExpression Break(QStringLiteral(R"(\R)"));
	for (const auto &line : stripped.split(Break)) if (!line.trimmed().isEmpty()) lines.push_back(line.trimmed());
	const auto value = lines.join(QLatin1Char('\n'));
	static const QRegularExpression Trivial(QStringLiteral(R"(\A[()\[\]<>«»., \n]*\z)"));
	return Trivial.match(value).hasMatch() ? QString() : value;
}

bool IsMediaUrl(const QUrl &url) {
	if (!CleanHttps(url)) return false;
	const auto host = url.host();
	return host.endsWith(QStringLiteral(".tiktok.com")) || host.endsWith(QStringLiteral(".tiktokcdn.com"))
		|| host.endsWith(QStringLiteral(".tiktokcdn-eu.com")) || host.endsWith(QStringLiteral(".tiktokcdn-us.com"));
}

QUrl Clip::quality(bool high, const QList<QUrl> &excluding) const {
	for (const auto &url : (high ? streams : standard + streams)) if (!excluding.contains(url)) return url;
	return media;
}

QList<QUrl> Clip::audioAlternatives() const {
	QList<QUrl> result;
	for (const auto &url : QList<QUrl>{original, standard.value(0)} + streams) {
		if (url != media) Append(result, url);
		if (result.size() >= 3) break;
	}
	return result;
}

Page ReadPage(const QByteArray &html, const QString &requestedId) {
	return Read(html, requestedId, nullptr);
}

QList<QUrl> PreviewCovers(const QByteArray &html, const QString &id) {
	QList<QUrl> result;
	if (!id.isEmpty()) Read(html, id, &result);
	return result;
}

namespace {

// Each operation is ephemeral and scoped to the requesting screen/account.
// Explicit redirect handling prevents a short URL from turning this into a
// generic network fetcher, and the byte limit applies before JSON parsing.
class PostRequest final : public QObject {
public:
	PostRequest(QObject *context, std::function<void(Page)> done)
	: QObject(context), _network(this), _done(std::move(done)) {
	}
	void start(const QUrl &input) {
		const auto canonical = CanonicalPost(input.toString(QUrl::FullyEncoded));
		if (canonical.isEmpty()) {
			QTimer::singleShot(0, this, [this] { fail(QStringLiteral("неверная ссылка")); });
		} else if (PostPath().match(canonical.path()).hasMatch()) {
			detail(canonical, false);
		} else {
			get(canonical, Phase::Short, 0);
		}
	}
private:
	enum class Phase { Short, Primary, Retry };
	void detail(const QUrl &canonical, bool retry) {
		_canonical = canonical;
		auto endpoint = canonical;
		if (!retry) {
			auto path = endpoint.path();
			path.replace(QStringLiteral("/photo/"), QStringLiteral("/video/"));
			endpoint.setPath(path);
			endpoint.setQuery(QStringLiteral("lang=ru-RU&region=US"));
		}
		get(endpoint, retry ? Phase::Retry : Phase::Primary, 0);
	}
	void fail(const QString &reason) {
		Page p;
		p.issue = reason;
		finish(std::move(p));
	}
	void finish(Page page) {
		auto callback = std::move(_done);
		// A consumer can synchronously close its window from this callback.
		// Do not destroy QNetworkReply while its finished signal is on the stack.
		setParent(nullptr);
		deleteLater();
		if (callback) callback(std::move(page));
	}
	void get(const QUrl &url, Phase phase, int hops) {
		auto request = QNetworkRequest(url);
		request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
		request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
		request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
		request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual);
		request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
		request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
		request.setRawHeader("Accept-Language", "ru-RU,ru;q=0.9,en-US;q=0.5");
		request.setRawHeader("Accept", "text/html");
		const auto ms = phase == Phase::Short ? 10000 : phase == Phase::Retry ? 8000 : 7000;
		auto reply = _network.get(request);
		reply->setReadBufferSize(65536);
		_buffer.clear();
		_overflow = false;
		_timedOut = false;
		auto timer = new QTimer(reply);
		timer->setSingleShot(true);
		connect(timer, &QTimer::timeout, reply, [this,reply] {
			_timedOut = true;
			reply->abort();
		});
		timer->start(ms);
		const auto receive = [this, reply] {
			if (_overflow || !reply->isOpen()) return;
			while (reply->bytesAvailable() > 0) {
				const auto bound = kMaxPageBytes + 1 - _buffer.size();
				const auto chunk = reply->read(std::min<qsizetype>(65536, bound));
				if (chunk.isEmpty()) break;
				_buffer.append(chunk);
				if (_buffer.size() > kMaxPageBytes) {
					_overflow = true;
					reply->abort();
					break;
				}
			}
		};
		connect(reply, &QNetworkReply::readyRead, this, receive);
		connect(reply, &QNetworkReply::finished, this, [this,reply,phase,hops,receive,timer] {
			timer->stop();
			receive();
			reply->deleteLater();
			if (_overflow) { fail(QStringLiteral("слишком большой ответ")); return; }
			const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
			const auto location = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
			if (status >= 300 && status < 400 && !location.isEmpty()) {
				const auto next = CanonicalPost(reply->url().resolved(location).toString(QUrl::FullyEncoded));
				if (hops >= 5 || next.isEmpty()) { fail(QStringLiteral("неверное перенаправление")); return; }
				if (phase == Phase::Short && PostPath().match(next.path()).hasMatch()) { detail(next, false); return; }
				get(next, phase, hops + 1);
				return;
			}
			if (phase == Phase::Short) { fail(QStringLiteral("не найдена прямая ссылка")); return; }
			auto result = Page{};
			const auto networkError = reply->error();
			if (status == 200 && networkError == QNetworkReply::NoError) {
				result = ReadPage(_buffer, _canonical.fileName());
			} else {
				result.issue = status ? QStringLiteral("HTTP %1").arg(status) : QStringLiteral("ошибка сети");
			}
			if (result.clips.isEmpty()) {
				const auto transient = status == 200 || status == 408 || (status >= 500 && status <= 599)
					|| _timedOut || networkError == QNetworkReply::TimeoutError || networkError == QNetworkReply::RemoteHostClosedError;
				if (phase == Phase::Primary && transient) {
					_firstCode = result.providerCode;
					detail(_canonical, true);
					return;
				}
				if (status == 200 || status == 404 || status == 410) {
					result.retryAfter = _firstCode && *_firstCode != 0 && _firstCode == result.providerCode ? 180 : 60;
				}
			}
			finish(std::move(result));
		});
	}
	QNetworkAccessManager _network;
	std::function<void(Page)> _done;
	QUrl _canonical;
	QByteArray _buffer;
	std::optional<int> _firstCode;
	bool _overflow = false;
	bool _timedOut = false;
};
} // namespace

void ResolvePost(const QUrl &url, QObject *context, std::function<void(Page)> done) {
	if (context && done) (new PostRequest(context, std::move(done)))->start(url);
}

} // namespace Pawlygram::Clips
