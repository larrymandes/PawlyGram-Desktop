// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once
#include <QtCore/QString>
#include <QtGui/QImage>

namespace Pawlygram::Appearance {
inline constexpr int IconCount = 5, PageCount = 6;
struct TourPage { QString title, text; };
[[nodiscard]] QString IconName(int index, bool russian);
[[nodiscard]] QImage IconImage(int index);
[[nodiscard]] TourPage Tour(int page, bool russian);
[[nodiscard]] int ReadIcon(const QString &file);
[[nodiscard]] bool SaveIcon(const QString &file, int icon);
} // namespace Pawlygram::Appearance
