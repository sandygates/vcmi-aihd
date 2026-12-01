/*
 * main.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "dialog/HighResModDialog.h"
#include "dialog/SimpleHighResDialog.h"

#include "../../lib/CConsoleHandler.h"
#include "../../lib/GameLibrary.h"
#include "../../lib/VCMIDirs.h"
#include "../../lib/filesystem/Filesystem.h"
#include "../../lib/logging/CBasicLogConfigurator.h"
#include "../../vcmiqt/launcherdirs.h"

#include <QApplication>
#include <QMessageBox>

#include <memory>

int main(int argc, char * argv[])
{
	QApplication app(argc, argv);
	QCoreApplication::setOrganizationName(QStringLiteral("VCMI"));
	QCoreApplication::setApplicationName(QStringLiteral("VCMI High Resolution Generator"));
	QCoreApplication::setApplicationVersion(QStringLiteral("1.0"));
	QDir::setCurrent(QCoreApplication::applicationDirPath());

	CLauncherDirs::prepare();
	CConsoleHandler console;
	CBasicLogConfigurator logConfigurator(
		VCMIDirs::get().userLogsPath() / "VCMI_HighResGenerator_Log.txt",
		&console
	);
	logConfigurator.configureDefault();

	try
	{
		initializeBaseFilesystem(false);
		auto library = std::make_unique<GameLibrary>();
		library->initializeFilesystem();
		library->initializeLibrary();
		setGameLibrary(std::move(library));
	}
	catch(const std::exception & exception)
	{
		QMessageBox::critical(
			nullptr,
			QCoreApplication::translate("HighResModDialog", "High-resolution generator"),
			QCoreApplication::translate("HighResModDialog", "Failed to initialize VCMI resources: %1").arg(exception.what())
		);
		return 1;
	}

	std::unique_ptr<QDialog> dialog;
	if(QCoreApplication::arguments().contains(QStringLiteral("--advanced")))
		dialog = std::make_unique<HighResModDialog>();
	else
		dialog = std::make_unique<SimpleHighResDialog>();
	dialog->show();
	const int result = app.exec();

	setGameLibrary(nullptr);
	CResourceHandler::destroy();
	return result;
}
