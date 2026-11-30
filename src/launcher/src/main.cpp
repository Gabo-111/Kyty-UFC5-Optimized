#include "mainDialog.h"
#include "launcherTheme.h"

#include <QApplication>
#include <QIcon>

// Performance switches for EA SPORTS UFC 5 on weak GPUs. The emulator inherits them from the
// launcher; a value already set in the environment wins.
static void SetPerformanceDefaults() {
	static constexpr const char* Switches[][2] = {
	    {"KYTY_OUTPUT_1080P", "1"},     // report a 1080p display instead of 4K
	    {"KYTY_TEXTURE_LOD_BIAS", "1"}, // surface textures one mip level lower
	    {"KYTY_MAX_ANISOTROPY", "2"},   // anisotropic filtering up to 2x
	    {"KYTY_ASYNC_PIPELINES", "1"},  // create new pipelines in the background
	    {"KYTY_READBACK_BATCH", "1"},   // download recently read GPU data together
	    {"KYTY_SUBMIT_COALESCE", "1"},  // fewer, larger GPU submits
	};
	for (const auto& entry: Switches) {
		if (!qEnvironmentVariableIsSet(entry[0])) {
			qputenv(entry[0], entry[1]);
		}
	}
}

int main(int argc, char* argv[]) {
	SetPerformanceDefaults();
	QApplication a(argc, argv);
	// Title bars and taskbars get the bolder small-size artwork.
	const QIcon small_art(QStringLiteral(":/icons/kyty-small.svg"));
	const QIcon large_art(QStringLiteral(":/icons/kyty.svg"));
	QIcon       icon;
	for (int size: {16, 24, 32, 48, 64}) {
		icon.addPixmap(small_art.pixmap(QSize(size, size), 1.0));
	}
	for (int size: {128, 256}) {
		icon.addPixmap(large_art.pixmap(QSize(size, size), 1.0));
	}
	QApplication::setWindowIcon(icon);
	LauncherTheme::Initialize(a);

	MainDialog w;

	w.emit Start();

	w.show();

	return QApplication::exec();
}
