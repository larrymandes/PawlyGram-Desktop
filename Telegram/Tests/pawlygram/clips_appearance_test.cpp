// Standalone validation of actual product Qt resources. Does not require a display.
#include "pawlygram/clips_appearance.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QSettings>
#include <QtCore/QSet>
#include <QtCore/QTemporaryDir>
#include <cstdlib>
#include <iostream>

using namespace Pawlygram::Appearance;
int checks = 0;
void check(bool value, int line) {
	++checks;
	if (!value) { std::cerr << "appearance check failed at " << line << "\n"; std::exit(1); }
}
#define CHECK(...) check((__VA_ARGS__), __LINE__)
int main(int argc, char **argv) {
	QCoreApplication app(argc, argv);
	auto tmp = QTemporaryDir();
	CHECK(tmp.isValid());
	const auto file = tmp.filePath(QStringLiteral("a/tdata/pawlygram-appearance.ini"));
	const auto other = tmp.filePath(QStringLiteral("b/tdata/pawlygram-appearance.ini"));
	CHECK(ReadIcon(file) == 0 && !QFile::exists(file));
	QSet<QByteArray> unique;
	for (int index = 0; index != IconCount; ++index) {
		const auto key = IconName(index, false);
		CHECK(!key.isEmpty() && !IconName(index, true).isEmpty());
		QFile blob(QStringLiteral(":/gui/pawlygram/%1.png").arg(key));
		CHECK(blob.open(QIODevice::ReadOnly));
		const auto binary = blob.readAll();
		const auto raw = QImage::fromData(binary, "PNG");
		CHECK(raw.size() == QSize(180, 180));
		unique.insert(QCryptographicHash::hash(binary, QCryptographicHash::Sha256));
		const auto icon = IconImage(index);
		CHECK(icon.size() == raw.size() && icon.hasAlphaChannel());
		CHECK(qAlpha(icon.pixel(0,0)) == 0 && icon.pixelColor(90,90) == raw.pixelColor(90,90));
		CHECK(SaveIcon(file, index) && ReadIcon(file) == index && ReadIcon(other) == 0);
	}
	CHECK(unique.size() == 5 && !QFile::exists(other));
	CHECK(!SaveIcon(file, -1) && !SaveIcon(file, IconCount) && !SaveIcon(QString(), 2));
	QSettings corrupt(file, QSettings::IniFormat);
	corrupt.setValue(QStringLiteral("window/icon"), QStringLiteral("../../other.png"));
	corrupt.sync();
	CHECK(ReadIcon(file) == 0 && IconImage(-1).isNull() && IconImage(IconCount).isNull());
	const auto welcome = QImage(QStringLiteral(":/gui/pawlygram/Welcome.png"));
	CHECK(welcome.size() == QSize(720,720) && welcome.hasAlphaChannel());
	const auto titles = QStringList{ QStringLiteral("PawlyGram"), QStringLiteral("Chats"), QStringLiteral("Clips"),
		QStringLiteral("Share"), QStringLiteral("Privacy"), QStringLiteral("Cloud chats") };
	for (int n=0; n!=PageCount; ++n) {
		CHECK(Tour(n, false).title == titles[n] && !Tour(n, true).title.isEmpty());
		CHECK(!Tour(n, true).text.isEmpty() && Tour(n, true).text != Tour(n, false).text);
	}
	CHECK(Tour(-1, false).title.isEmpty() && Tour(PageCount, true).title.isEmpty());
	std::cout << checks << " appearance checks passed: 5 actual icons, tour, profile persistence.\n";
}
