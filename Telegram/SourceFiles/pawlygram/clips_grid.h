// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once
#include "pawlygram/clips_domain.h"
#include <QtWidgets/QListWidget>
#include <memory>

namespace Pawlygram::Clips {
struct GridEntry { QString key; QUrl post; QString sender; };
struct GridSnapshot { QList<GridEntry> entries; bool permitted=false, loading=false, hasMore=false; };
class ClipGrid final : public QListWidget {
public:
	ClipGrid(QWidget *parent, QString unnamed);
	~ClipGrid() override;
	void updateRows(const GridSnapshot &snapshot, bool preload);
	void clearContent();
	[[nodiscard]] std::optional<Clip> cached(const QString &key) const;
	std::function<void(QString)> selected;
	std::function<void()> more;
	std::function<bool()> allowed;
	std::function<bool(const QString&,const Clip&)> accept;
protected:
	void resizeEvent(QResizeEvent *event) override;
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override;
private:
	struct Private;
	const std::unique_ptr<Private> _p;
};
} // namespace Pawlygram::Clips
