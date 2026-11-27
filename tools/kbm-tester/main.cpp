// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// The keyboard and mouse tester as a program of its own: the window "chiaki --kbm-test"
// opens (mock console and practice range), without the rest of chiaki-ng.
//
//     chiaki-kbm-tester                 the window
//     chiaki-kbm-tester --kbm-check     the automatic checks only, as text
//     chiaki-kbm-tester --kbm-settings  the settings screen

#include "kbminput.h"
#include "kbmsettingsdialog.h"

#include <QApplication>

int main(int argc, char **argv)
{
	QApplication app(argc, argv);
	QCoreApplication::setApplicationName(QStringLiteral("chiaki-ng keyboard and mouse tester"));
	if(app.arguments().contains(QStringLiteral("--kbm-settings")))
		return KbmRunSettings();
	return KbmRunTest(app.arguments().contains(QStringLiteral("--kbm-check")));
}
