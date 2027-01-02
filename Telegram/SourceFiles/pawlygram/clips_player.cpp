// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_player.h"

#include "pawlygram/clips_media_request.h"
#include "pawlygram/clips_cache.h"
#include "calls/calls_instance.h"
#include "core/application.h"
#include "media/player/media_player_instance.h"
#include "media/audio/media_audio.h"
#include "media/audio/media_audio_capture.h"
#include "media/streaming/media_streaming_document.h"
#include "media/streaming/media_streaming_instance.h"
#include "media/streaming/media_streaming_loader_local.h"
#include "media/streaming/media_streaming_player.h"
#include "storage/cache/storage_cache_types.h"

#include <QtCore/QElapsedTimer>
#include <QtCore/QHash>
#include <QtCore/QTimer>
#include <QtGui/QGuiApplication>
#include <QtGui/QPainter>
#include <QtGui/QNativeGestureEvent>
#include <QtWidgets/QGestureEvent>
#include <QtWidgets/QPinchGesture>
#include <QtNetwork/QNetworkAccessManager>

namespace Pawlygram::Clips {
namespace {
namespace Stream = Media::Streaming;
constexpr qint64 kWholeMediaLimit = 64 * 1024 * 1024;

class RangeLoader final : public Stream::Loader, public base::has_weak_ptr {
public:
	RangeLoader(MediaBytes first, QUrl key, MediaCache *cache)
	: _size(first.total), _url(std::move(first.finalUrl)), _key(std::move(key)), _cache(cache),
	  _validator(std::move(first.validator)), _first(std::move(first.data)) {
	}
	Storage::Cache::Key baseCacheKey() const override { return {}; }
	int64 size() const override { return _size; }
	void load(int64 offset) override {
		// Reader calls from the decode thread. The HTTP manager, its replies
		// and part events belong to the UI thread, like LoaderMtproto.
		crl::on_main(this, [=] {
			if (!_cache || !_cache->permitted()) { _parts.fire({ Stream::LoadedPart::kFailedOffset, {} }); return; }
			if (!offset) {
				_parts.fire({ 0, _first });
				return;
			}
			if (_requests.contains(offset)) return;
			const auto job = new QObject(&_network);
			_requests.insert(offset, job);
			_cache->fetch(&_network, job, _key, _url, ByteSpan{ offset, kPartSize },
				kPartSize, _validator, [=](MediaBytes result) {
					_requests.remove(offset);
					job->deleteLater();
					if (result.total != _size || result.data.isEmpty()) {
						_parts.fire({ Stream::LoadedPart::kFailedOffset, {} });
					} else {
						_parts.fire({ offset, std::move(result.data) });
					}
				});
		});
	}
	void cancel(int64 offset) override {
		crl::on_main(this, [=] { delete _requests.take(offset); });
	}
	void stop() override {
		crl::on_main(this, [=] {
			const auto pending = std::exchange(_requests, {});
			for (auto job : pending) delete job;
		});
	}
	void resetPriorities() override {}
	void setPriority(int) override {}
	void tryRemoveFromQueue() override {}
	rpl::producer<Stream::LoadedPart> parts() const override { return _parts.events(); }
	rpl::producer<Stream::SpeedEstimate> speedEstimate() const override {
		return rpl::never<Stream::SpeedEstimate>();
	}
	void attachDownloader(not_null<Storage::StreamedFileDownloader*>) override {}
	void clearAttachedDownloader() override {}
private:
	const int64 _size;
	const QUrl _url, _key;
	QPointer<MediaCache> _cache;
	const QByteArray _validator, _first;
	QNetworkAccessManager _network;
	QHash<int64, QObject*> _requests;
	rpl::event_stream<Stream::LoadedPart> _parts;
};

std::unique_ptr<Stream::Loader> FromBytes(MediaBytes result, const QUrl &key, MediaCache *cache) {
	if (result.data.isEmpty()) return {};
	if (!result.total || result.total == result.data.size()) {
		return Stream::MakeBytesLoader(result.data);
	}
	return std::make_unique<RangeLoader>(std::move(result),key,cache);
}

QRect FrameRect(QSize source, QRect bounds, bool fit) {
	if (source.isEmpty() || bounds.isEmpty()) return {};
	const auto aspect = double(source.width()) / source.height();
	const auto coverage = (double(bounds.width()) / bounds.height()) / aspect;
	const auto fill = !fit && bounds.height() > bounds.width()
		&& std::abs(aspect - 9. / 16) <= .035
		&& std::min(coverage, 1. / coverage) >= .76;
	auto result = QRect(QPoint(), source.scaled(bounds.size(),
		fill ? Qt::KeepAspectRatioByExpanding : Qt::KeepAspectRatio));
	result.moveCenter(bounds.center());
	return result;
}

} // namespace

struct ClipPlayer::Private {
	explicit Private(ClipPlayer *self) : owner(self) {
		using namespace rpl::mappers;
		rpl::combine(Core::App().calls().currentCallValue(),
			Core::App().calls().currentGroupCallValue(), _1 || _2
		) | rpl::on_next([=](bool active) {
			inCall = active;
			sync();
		}, lifetime);
		Core::App().passcodeLockValue() | rpl::on_next([=](bool value) {
			locked = value;
			sync();
		}, lifetime);
		const auto global = Media::Player::instance();
		auto otherPlayback = [=] {
			const auto active = global->isPlaying(AudioMsgId::Type::Voice)
				|| global->isPlaying(AudioMsgId::Type::Song);
			if (active != externalAudio) { externalAudio = active; sync(); }
		};
		global->updatedNotifier() | rpl::on_next(otherPlayback, lifetime);
		otherPlayback();
		if (const auto capture = Media::Capture::instance()) {
			recording = capture->started();
			capture->startedChanges() | rpl::on_next([this](bool active) {
				recording = active; sync();
			}, lifetime);
		}
		QObject::connect(qGuiApp, &QGuiApplication::applicationStateChanged,
			owner, [=](Qt::ApplicationState) { sync(); });
	}

	void notify() {
		owner->update();
		if (owner->changed) owner->changed();
	}
	bool held() const {
		return paused || inCall || locked || externalAudio || recording || !owner->isVisible()
			|| (QGuiApplication::applicationState() != Qt::ApplicationActive);
	}
	void sync() {
		for (auto slot : { movie.get(), sound.get(), motion.get() }) {
			if (slot) {
				if (held()) slot->pause(); else slot->resume();
			}
		}
	}
	void clear() {
		++generation;
		++slideGeneration;
		++playEpoch;
		job.reset();
		slideJob.reset();
		movie.reset();
		sound.reset();
		motion.reset();
		photo = {}; album.clear();
		clip = {};
		tried.clear(); audioUrls.clear();
		position = duration = 0;
		page = 0;
		paused = boost = painted = false; zoom = 1.; focal = QPointF(.5,.5);
		state = Status::Empty;
	}
	void start(std::unique_ptr<Stream::Instance> &slot, Stream::Mode mode,
			qint64 at = 0) {
		if (!slot) return;
		Stream::PlaybackOptions options;
		options.mode = mode;
		options.position = std::max<qint64>(0, at);
		options.volume = (muted || mode == Stream::Mode::Video) ? 0. : 1.;
		options.speed = boost ? 2. : 1.;
		options.loop = (mode != Stream::Mode::Both);
		slot->play(options);
		if (held()) slot->pause();
	}
	void make(std::unique_ptr<Stream::Instance> &slot,
			std::unique_ptr<Stream::Loader> loader, Stream::Mode mode) {
		slot = std::make_unique<Stream::Instance>(
			std::make_shared<Stream::Document>(std::move(loader)), nullptr);
		auto item = slot.get();
		auto slotPtr = &slot;
		const auto gen = generation;
		const auto epoch = ++nextInstance;
		if (slotPtr == &movie) playEpoch = epoch;
		item->lockPlayer();
		item->player().updates() | rpl::on_next_error(
			[=](Stream::Update &&update) {
				if (gen != generation || slotPtr->get() != item) return;
				v::match(update.data, [&](const Stream::Information &info) {
					if (slotPtr == &movie) {
						duration = info.video.state.duration;
						if (duration <= 0 || duration >= Media::kDurationUnavailable) duration = 0;
						state = Status::Ready;
					}
					notify();
				}, [&](const Stream::UpdateVideo &at) {
					if (slotPtr == &movie) {
						position = at.position;
						owner->update();
						if (!controls.isValid() || controls.elapsed() >= 180) { controls.restart(); notify(); }
					} else {
						owner->update();
					}
				}, [&](const Stream::Finished &) {
					if (slotPtr == &movie) {
						// Restart a video with sound through the normal playback
						// API. The decoder only supports native looping for one track.
						QTimer::singleShot(0, job.get(), [=] {
							if (gen == generation && epoch == playEpoch) start(movie, mode);
						});
					}
				}, [](const auto &) {});
			}, [=](Stream::Error &&) {
				QTimer::singleShot(0, job.get(), [=] {
					if (gen != generation || slotPtr->get() != item) return;
					slotPtr->reset();
					if (slotPtr == &movie) {
						if (epoch == playEpoch) loadVideo();
					} else if (slotPtr == &sound) {
						loadSound();
					} else {
						notify();
					}
				});
			}, item->lifetime());
		start(slot, mode);
	}
	void dropWarm() { if (cache) cache->cancelWarm(); }
	void warm(const Clip &candidate, bool high, int budgetMiB) {
		if (!cache || budgetMiB <= 0 || locked || inCall || !owner->isVisible()) return;
		if (!candidate.photos.isEmpty()) cache->warmGallery(candidate.photos.front(),int(candidate.photos.size()));
		else cache->warm(candidate.quality(high));
	}
	void fetchStream(QObject *context, QUrl url,
			std::function<void(std::unique_ptr<Stream::Loader>)> done) {
		const auto store = cache;
		if (!store || !store->permitted()) {
			QTimer::singleShot(0, context, [done = std::move(done)] { done(nullptr); });
			return;
		}
		store->fetch(&network, context, url, url, ByteSpan{ 0, Stream::Loader::kPartSize },
			kWholeMediaLimit, {}, [store,url,done = std::move(done)](MediaBytes result) {
				done(store && store->permitted() ? FromBytes(std::move(result),url,store) : nullptr);
			});
	}
	void loadVideo() {
		const auto url = clip.quality(hd, tried);
		if (!IsMediaUrl(url) || tried.contains(url) || tried.size() >= 12) {
			state = Status::Failed;
			notify();
			return;
		}
		tried.push_back(url);
		fetchStream(job.get(), url, [=](std::unique_ptr<Stream::Loader> loader) {
			if (!loader) { loadVideo(); return; }
			make(movie, std::move(loader), Stream::Mode::Both);
		});
	}
	void loadSound() {
		if (audioUrls.isEmpty() || !job) return;
		const auto url = audioUrls.takeFirst();
		fetchStream(job.get(), url, [=](std::unique_ptr<Stream::Loader> loader) {
			if (loader) make(sound, std::move(loader), Stream::Mode::Audio); else loadSound();
		});
	}
	void loadPhoto() {
		++slideGeneration;
		const auto sg = slideGeneration;
		slideJob = std::make_unique<QObject>();
		motion.reset();
		photo = {}; painted = false;
		state = Status::Loading;
		notify();
		if (!cache || !cache->permitted()) { state = Status::Failed; notify(); return; }
		if (pins != cache->retentionLifetime()) {
			QObject::disconnect(pinsChanged);
			pins = cache->retentionLifetime();
			album.clear();
			pinsChanged = QObject::connect(pins, &QObject::destroyed, owner, [this] { album.clear(); });
		}
		auto imageFor = [this,sg](int index, bool prefetch) {
			if (index < 0 || index >= clip.photos.size()) return;
			const auto url = clip.photos[index];
			const auto assign = [=](QImage frame, bool retain) {
				if (sg != slideGeneration || !cache || !cache->permitted()) return;
				if (retain && !frame.isNull() && pins == cache->retentionLifetime()) album.insert(url, frame);
				if (index != page) return;
				photo = std::move(frame);
				state = photo.isNull() ? Status::Failed : Status::Ready;
				notify();
			};
			if (const auto i = album.constFind(url); i != album.cend()) assign(*i,false);
			else cache->fetchPhoto(slideJob.get(),url,int(clip.photos.size()),prefetch,assign);
		};
		imageFor(page,false);
		if (cache->warmingAllowed()) { imageFor(page-1,true); imageFor(page+1,true); }
		if (page < clip.motion.size() && IsMediaUrl(clip.motion[page])) {
			fetchStream(slideJob.get(), clip.motion[page],
				[=](std::unique_ptr<Stream::Loader> loader) {
					if (sg == slideGeneration && loader) {
						make(motion, std::move(loader), Stream::Mode::Video);
					}
				});
		}
	}
	ClipPlayer *const owner;
	QNetworkAccessManager network;
	std::unique_ptr<QObject> job, slideJob;
	QPointer<MediaCache> cache;
	std::unique_ptr<Stream::Instance> movie, sound, motion;
	rpl::lifetime lifetime;
	Clip clip;
	QList<QUrl> tried, audioUrls;
	QImage photo;
	QHash<QUrl,QImage> album;
	QPointer<QObject> pins;
	QMetaObject::Connection pinsChanged;
	QElapsedTimer controls;
	Status state = Status::Empty;
	int page = 0;
	quint64 generation = 0, slideGeneration = 0, nextInstance = 0, playEpoch = 0;
	qint64 position = 0, duration = 0;
	bool hd = true, fit = false, paused = false, muted = false, boost = false;
	bool inCall = false, locked = false, painted = false, externalAudio = false, recording = false;
	qreal zoom = 1.; QPointF focal = QPointF(.5,.5);
};

ClipPlayer::ClipPlayer(QWidget *parent) : QWidget(parent), _p(std::make_unique<Private>(this)) {
	setAttribute(Qt::WA_OpaquePaintEvent);
	grabGesture(Qt::PinchGesture);
}
ClipPlayer::~ClipPlayer() { QObject::disconnect(_p->pinsChanged); changed = {}; _p->clear(); }
void ClipPlayer::setMediaCache(MediaCache *cache) { _p->cache = cache; }
void ClipPlayer::clear(bool keepWarm) {
	_p->clear(); if (!keepWarm) _p->dropWarm(); _p->notify();
}
void ClipPlayer::warm(const Clip &clip, bool hd, int budgetMiB) { _p->warm(clip,hd,budgetMiB); }
void ClipPlayer::dropWarm() { _p->dropWarm(); }
void ClipPlayer::showClip(Clip clip, bool hd, bool fit, bool muted) {
	_p->clear();
	_p->clip = std::move(clip);
	_p->job = std::make_unique<QObject>();
	_p->hd = hd; _p->fit = fit; _p->muted = muted;
	_p->state = Status::Loading;
	if (_p->clip.photos.isEmpty()) {
		_p->loadVideo();
	} else {
		_p->loadPhoto();
		_p->audioUrls.clear();
		if (IsMediaUrl(_p->clip.audio)) _p->audioUrls.push_back(_p->clip.audio);
		if (!_p->muted) _p->loadSound();
	}
	_p->notify();
}
void ClipPlayer::setPaused(bool value) {
	_p->paused = value; _p->sync(); _p->notify();
}
void ClipPlayer::setMuted(bool value) {
	if (_p->muted == value) return;
	_p->muted = value;
	if (!_p->clip.photos.isEmpty() && !value && !_p->sound) _p->loadSound();
	for (auto slot : { _p->movie.get(), _p->sound.get() }) {
		if (slot) slot->setVolume(value ? 0. : 1.);
	}
	_p->notify();
}
void ClipPlayer::setBoost(bool value) {
	_p->boost = value;
	for (auto slot : { _p->movie.get(), _p->motion.get(), _p->sound.get() }) {
		if (slot) slot->setSpeed(value ? 2. : 1.);
	}
}
void ClipPlayer::setFit(bool value) { _p->fit = value; update(); }
void ClipPlayer::zoomBy(qreal factor, QPointF center) {
	if (_p->state != Status::Ready || !std::isfinite(factor) || factor <= 0.) return;
	const auto next = std::clamp(_p->zoom*factor, 1., 4.);
	if (_p->zoom <= 1.01 || next < 1.01) {
		_p->focal = QPointF(std::clamp(center.x()/std::max(1,width()),0.,1.),
			std::clamp(center.y()/std::max(1,height()),0.,1.));
	}
	_p->zoom = next; update();
}
bool ClipPlayer::event(QEvent *e) {
	if (e->type() == QEvent::Gesture) {
		const auto event = static_cast<QGestureEvent*>(e);
		if (auto pinch = static_cast<QPinchGesture*>(event->gesture(Qt::PinchGesture))) {
			if (pinch->state() == Qt::GestureFinished || pinch->state() == Qt::GestureCanceled) {
				_p->zoom = 1.; update();
			} else if (pinch->lastScaleFactor() > 0) {
				zoomBy(pinch->scaleFactor()/pinch->lastScaleFactor(),pinch->centerPoint());
			}
			event->accept(pinch); return true;
		}
	}
	if (e->type() == QEvent::NativeGesture) {
		const auto native = static_cast<QNativeGestureEvent*>(e);
		if (native->gestureType() == Qt::ZoomNativeGesture) {
			zoomBy(1.+native->value(),native->position()); e->accept(); return true;
		} else if (native->gestureType() == Qt::EndNativeGesture) {
			_p->zoom = 1.; update(); e->accept(); return true;
		}
	}
	return QWidget::event(e);
}
void ClipPlayer::seek(qint64 at) {
	if (!_p->movie || !_p->duration) return;
	_p->start(_p->movie, Stream::Mode::Both, std::clamp<qint64>(at, 0, _p->duration - 1));
}
void ClipPlayer::slide(int step) {
	if (!step || _p->clip.photos.isEmpty()) return;
	const auto next = std::clamp(_p->page + step, 0, int(_p->clip.photos.size()) - 1);
	if (_p->page != next) {
		_p->page = next; _p->loadPhoto();
	}
}
bool ClipPlayer::paused() const { return _p->paused; }
bool ClipPlayer::activelyViewing() const { return _p->painted && !_p->held() && _p->state == Status::Ready; }
bool ClipPlayer::muted() const { return _p->muted; }
int ClipPlayer::slideIndex() const { return _p->page; }
int ClipPlayer::slideCount() const { return int(_p->clip.photos.size()); }
qint64 ClipPlayer::position() const { return _p->position; }
qint64 ClipPlayer::duration() const { return _p->duration; }
ClipPlayer::Status ClipPlayer::status() const { return _p->state; }
void ClipPlayer::hideEvent(QHideEvent *event) { QWidget::hideEvent(event); _p->sync(); }
void ClipPlayer::showEvent(QShowEvent *event) { QWidget::showEvent(event); _p->sync(); }
void ClipPlayer::paintEvent(QPaintEvent *) {
	QPainter painter(this);
	painter.fillRect(rect(), Qt::black);
	if (_p->locked) return;
	// Inspect pixels without asking FFmpeg to allocate a 4x oversized
	// output buffer. Transform at paint time; preserve the zoom anchor.
	if (_p->zoom > 1.) {
		const auto origin = QPointF(width()*_p->focal.x(), height()*_p->focal.y());
		painter.translate(origin); painter.scale(_p->zoom,_p->zoom); painter.translate(-origin);
	}
	const auto stream = _p->movie ? _p->movie.get() : _p->motion.get();
	if (stream && stream->ready()) {
		const auto target = FrameRect(stream->player().videoSize(), rect(), _p->fit);
		if (!target.isEmpty()) {
			auto request = Stream::FrameRequest();
			const auto wanted = target.size() * devicePixelRatioF();
			request.resize = request.outer = wanted.scaled(wanted.boundedTo(QSize(3840,3840)), Qt::KeepAspectRatio);
			const auto image = stream->frame(request);
			if (!image.isNull()) {
				_p->painted = true;
				painter.drawImage(target, image);
				stream->markFrameShown();
				return;
			}
		}
	}
	if (!_p->photo.isNull()) {
		_p->painted = true;
		painter.setRenderHint(QPainter::SmoothPixmapTransform);
		painter.drawImage(FrameRect(_p->photo.size(), rect(), _p->fit), _p->photo);
	}
}

} // namespace Pawlygram::Clips

