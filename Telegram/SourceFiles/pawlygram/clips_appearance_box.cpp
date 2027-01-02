// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_appearance_box.h"

#include "pawlygram/clips_appearance.h"
#include "core/application.h"
#include "lang/lang_keys.h"
#include "mainwindow.h"
#include "tray.h"
#include "ui/boxes/confirm_box.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/labels.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"
#include "styles/style_boxes.h"
#include "styles/style_layers.h"

#include <QtCore/QDir>
#include <QtWidgets/QLabel>

namespace Pawlygram::Appearance {
namespace {
QString File() {
	return cWorkingDir().isEmpty() ? QString() : QDir(cWorkingDir()).filePath(u"tdata/pawlygram-appearance.ini"_q);
}
struct Cache { QString file; int selected = 0; QImage logo; };
Cache &IconCache() {
	static Cache cache;
	const auto file = File();
	if (cache.file != file || cache.logo.isNull()) {
		cache.file = file;
		cache.selected = ReadIcon(file);
		cache.logo = IconImage(cache.selected);
	}
	return cache;
}
bool Ru() {
	const auto id = Lang::Id();
	return id.isEmpty() ? QLocale::system().language() == QLocale::Russian : id.startsWith(u"ru");
}
}
int CurrentIcon() { return IconCache().selected; }
const QImage &ApplicationMark() { return IconCache().logo; }

void ShowIconPicker(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto ru = Ru();
		box->setTitle(rpl::single(ru ? u"Значок приложения"_q : u"Application icon"_q));
		const auto group = std::make_shared<Ui::RadiobuttonGroup>(CurrentIcon());
		for (int i = 0; i != IconCount; ++i) {
			const auto row = box->addRow(object_ptr<Ui::Radiobutton>(
				box, group, i, IconName(i, ru), st::defaultBoxCheckbox));
			const auto preview = new QLabel(row);
			preview->setAttribute(Qt::WA_TransparentForMouseEvents);
			const auto image = IconImage(i);
			const auto size = std::min(32, std::max(16, row->height()));
			const auto dpr = style::DevicePixelRatio();
			auto pm = QPixmap::fromImage(image).scaled(
				size * dpr, size * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation);
			pm.setDevicePixelRatio(dpr);
			preview->setPixmap(pm);
			preview->resize(size, size);
			row->sizeValue() | rpl::on_next([=](QSize s) {
				preview->move(s.width() - size, (s.height() - size) / 2);
			}, row->lifetime());
			preview->show();
		}
		const auto info = box->addRow(object_ptr<Ui::FlatLabel>(box, ru
			? u"Меняет значок открытых окон и цветной значок в области уведомлений. У .exe и закреплённого ярлыка остаётся значок сборки."_q
			: u"Changes open windows and the color system-tray icon. The executable and pinned shortcut keep their installed icon."_q, st::boxLabel));
		box->addButton(tr::lng_settings_save(), [=] {
			const auto i = group->current();
			const auto logo = IconImage(i);
			if (logo.isNull() || !SaveIcon(File(), i)) {
				info->setText(ru ? u"Не удалось сохранить выбор."_q : u"Could not save your selection."_q);
				return;
			}
			auto &cache = IconCache();
			cache.selected = i;
			cache.logo = logo;
			Core::App().refreshApplicationIcon();
			Core::App().enumerateWindows([](not_null<Window::Controller*> w) { w->widget()->updateWindowIcon(); });
			Core::App().tray().updateIconCounters();
			box->closeBox();
		});
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

void ShowWelcome(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto ru = Ru();
		const auto page = box->lifetime().make_state<rpl::variable<int>>(0);
		const auto mark = box->addRow(object_ptr<Ui::RpWidget>(box));
		mark->resize(96, 96);
		mark->setMinimumHeight(96);
		mark->paintRequest() | rpl::on_next([=] {
			static const auto image = QImage(u":/gui/pawlygram/Welcome.png"_q);
			auto p = QPainter(mark);
			p.setRenderHint(QPainter::SmoothPixmapTransform);
			p.drawImage(QRect((mark->width()-88)/2, 4, 88, 88), image);
		}, mark->lifetime());
		const auto text = box->addRow(object_ptr<Ui::FlatLabel>(box, QString(), st::boxLabel));
		page->value() | rpl::on_next([=](int n) {
			const auto entry = Tour(n,ru);
			box->setTitle(rpl::single(entry.title + u" · %1/%2"_q.arg(n+1).arg(PageCount)));
			text->setText(entry.text);
			box->clearButtons();
			if (n+1 < PageCount) box->addButton(rpl::single(ru ? u"Дальше"_q : u"Next"_q), [=] { *page = n+1; });
			if (n) box->addButton(rpl::single(ru ? u"Назад"_q : u"Back"_q), [=] { *page = n-1; });
			box->addButton(tr::lng_close(), [=] { box->closeBox(); });
		}, box->lifetime());
	}));
}
} // namespace Pawlygram::Appearance
