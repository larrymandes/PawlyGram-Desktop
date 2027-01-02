// PawlyGram Desktop. See LICENSE for licensing details.
#include "pawlygram/clips_appearance.h"
#include <QtCore/QFileInfo>
#include <QtCore/QSettings>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <array>

namespace Pawlygram::Appearance {
namespace {
constexpr std::array keys = {"Blue","Lilac","Mint","Coral","Amber"};
constexpr std::array ruNames = {"Голубой","Сиреневый","Мятный","Коралловый","Янтарный"};
struct Entry { const char *enTitle,*ruTitle,*en,*ru; };
constexpr std::array<Entry, PageCount> pages = {{
	{"PawlyGram","PawlyGram","An unofficial client in the Telegram ecosystem,\nbuilt with the Telegram API.",
		"Неофициальный клиент в экосистеме Telegram.\nИспользует Telegram API."},
	{"Chats","Чаты","Open your Telegram chats\nand pick up where you left off.",
		"Ваши чаты Telegram и каналы уже здесь.\nПросто войдите."},
	{"Clips","Клипы","Watch TikTok clips from your chats\nin a single feed.",
		"Смотрите ролики TikTok из ваших чатов\nв одной ленте."},
	{"Share","Общение","Send photos, videos and files\nto friends and groups.",
		"Делитесь фото и видео с друзьями\nи в группах."},
	{"Privacy","Приватность","Choose who can call you\nand see your phone number.",
		"Выберите, кто может звонить\nи видеть ваш номер."},
	{"Cloud chats","Облачные чаты","Continue conversations across\nyour phone and computer.",
		"Начните чат на телефоне\nи продолжите на компьютере."}
}};
bool valid(int i) { return i >= 0 && i < IconCount; }
}
QString IconName(int i, bool ru) {
	return valid(i) ? QString::fromUtf8(ru ? ruNames[i] : keys[i]) : QString();
}
QImage IconImage(int i) {
	if (!valid(i)) return {};
	const auto source = QImage(QStringLiteral(":/gui/pawlygram/%1.png").arg(QString::fromLatin1(keys[i])));
	if (source.isNull()) return {};
	// iOS masks app art in SpringBoard. Give the same unaltered square art a
	// rounded silhouette on the Windows title bar and taskbar.
	auto image = QImage(source.size(), QImage::Format_ARGB32_Premultiplied);
	image.fill(Qt::transparent);
	auto p = QPainter(&image);
	p.setRenderHint(QPainter::Antialiasing);
	auto shape = QPainterPath();
	const auto r = source.width() * .21;
	shape.addRoundedRect(QRectF(source.rect()), r, r);
	p.setClipPath(shape);
	p.drawImage(0, 0, source);
	return image;
}
TourPage Tour(int page, bool ru) {
	if (page < 0 || page >= PageCount) return {};
	const auto &p = pages[page];
	return { QString::fromUtf8(ru ? p.ruTitle : p.enTitle), QString::fromUtf8(ru ? p.ru : p.en) };
}
int ReadIcon(const QString &file) {
	if (file.isEmpty()) return 0;
	auto store = QSettings(file, QSettings::IniFormat);
	const auto key = store.value(QStringLiteral("window/icon")).toString();
	for (int i = 0; i != IconCount; ++i) {
		if (key == QString::fromLatin1(keys[i])) return i;
	}
	return 0;
}
bool SaveIcon(const QString &file, int icon) {
	if (file.isEmpty() || !valid(icon)) return false;
	auto store = QSettings(file, QSettings::IniFormat);
	store.setValue(QStringLiteral("window/icon"), QString::fromLatin1(keys[icon]));
	store.sync();
	return store.status() == QSettings::NoError;
}
} // namespace Pawlygram::Appearance
