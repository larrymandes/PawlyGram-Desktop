// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once

#include "pawlygram/clips_domain.h"
#include <QtWidgets/QWidget>
#include <functional>
#include <memory>

namespace Pawlygram::Clips {

class MediaCache;

// Plays provider-authorized media using the same FFmpeg backend as Telegram's
// media viewer. Owning widget lifetime cancels the HTTP and decode pipeline.
class ClipPlayer final : public QWidget {
public:
	explicit ClipPlayer(QWidget *parent);
	~ClipPlayer() override;
	void showClip(Clip clip, bool hd, bool fit, bool muted);
	void setMediaCache(MediaCache *cache);
	void clear(bool keepWarm = false);
	void warm(const Clip &clip, bool hd, int budgetMiB);
	void dropWarm();
	void setPaused(bool paused);
	void setMuted(bool muted);
	void setBoost(bool boost);
	void setFit(bool fit);
	void zoomBy(qreal factor, QPointF center);
	void seek(qint64 position);
	void slide(int step);
	[[nodiscard]] bool paused() const;
	[[nodiscard]] bool activelyViewing() const;
	[[nodiscard]] bool muted() const;
	[[nodiscard]] int slideIndex() const;
	[[nodiscard]] int slideCount() const;
	[[nodiscard]] qint64 position() const;
	[[nodiscard]] qint64 duration() const;
	// Error/status codes, independent of the UI language.
	enum class Status { Empty, Loading, Ready, Failed };
	[[nodiscard]] Status status() const;
	std::function<void()> changed;
protected:
	bool event(QEvent *event) override;
	void paintEvent(QPaintEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	void showEvent(QShowEvent *event) override;
private:
	struct Private;
	const std::unique_ptr<Private> _p;
};

} // namespace Pawlygram::Clips

