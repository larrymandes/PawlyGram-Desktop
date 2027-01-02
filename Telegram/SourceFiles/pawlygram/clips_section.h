// PawlyGram Desktop. See LICENSE for licensing details.
#pragma once

#include <memory>
#include <QtCore/QUrl>

namespace Window { class SectionMemento; }

namespace Pawlygram::Clips {
[[nodiscard]] std::shared_ptr<Window::SectionMemento> MakeSection();
[[nodiscard]] std::shared_ptr<Window::SectionMemento> MakeSection(QUrl target, quint64 peer, int message);
} // namespace Pawlygram::Clips
