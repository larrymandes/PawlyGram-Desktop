// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once
#include "pawlygram/clips_domain.h"
#include <memory>

class QNetworkAccessManager;
namespace Pawlygram::Clips {
// Called only after the user chose a destination. With allPhotos, target is
// the parent directory for a new album. Otherwise it is the chosen file.
// Destroying the job drops temporary data without replacing the destination.
std::unique_ptr<QObject> SaveMedia(Clip clip, int slide, bool allPhotos,
	QString target, std::function<bool()> allowed, std::function<void(bool)> done);
} // namespace Pawlygram::Clips
