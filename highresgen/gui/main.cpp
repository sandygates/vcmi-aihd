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

#include "common/HighResDialogHelpers.h"
#include "common/HighResLocalization.h"
#include "dialog/HighResModDialog.h"
#include "dialog/SimpleHighResDialog.h"

#include "../../lib/CConsoleHandler.h"
#include "../../lib/GameLibrary.h"
#include "../../lib/VCMIDirs.h"
#include "../../lib/filesystem/Filesystem.h"
#include "../../lib/logging/CBasicLogConfigurator.h"
#include "../../lib/logging/CLogger.h"
#include "../../vcmiqt/convpathqstring.h"
#include "../../vcmiqt/launcherdirs.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QMessageBox>
#include <QTimer>

#include <memory>

namespace
{
void qtMessageHandler(
	QtMsgType type,
	const QMessageLogContext & context,
	const QString & message
)
{
	const std::string text = message.toStdString();
	const char * category = context.category != nullptr
		? context.category
		: "qt";

	switch(type)
	{
	case QtDebugMsg:
		logGlobal->debug("[Qt:%s] %s", category, text);
		break;
	case QtInfoMsg:
		logGlobal->info("[Qt:%s] %s", category, text);
		break;
	case QtWarningMsg:
		logGlobal->warn("[Qt:%s] %s", category, text);
		break;
	case QtCriticalMsg:
		logGlobal->error("[Qt:%s] %s", category, text);
		break;
	case QtFatalMsg:
		logGlobal->error("[Qt:%s] fatal: %s", category, text);
		break;
	}
}

bool initializeVcmi(QString & error)
{
	QElapsedTimer timer;
	timer.start();
	logGlobal->info("Simple GUI mode: initializing VCMI resources");
	try
	{
		initializeBaseFilesystem(false);
		const auto * baseLoader = CResourceHandler::get();
		if(baseLoader == nullptr || !baseLoader->existsResource(ResourcePath("DATA/GENRLTXT.TXT")))
		{
			error = QCoreApplication::translate(
				"HighResModDialog",
				"Heroes III game data was not found. Please install or import the game data in VCMI Launcher first."
			);
			return false;
		}
		logGlobal->info(
			"Simple GUI mode: base filesystem initialized in %lld ms",
			timer.elapsed()
		);
		return true;
	}
	catch(const std::exception & exception)
	{
		error = QString::fromUtf8(exception.what());
		logGlobal->error(
			"Simple GUI mode: VCMI resource initialization failed after %lld ms: %s",
			timer.elapsed(),
			error.toStdString()
		);
		return false;
	}
}
}

int main(int argc, char * argv[])
{
	QElapsedTimer startupTimer;
	startupTimer.start();
	QApplication app(argc, argv);
	QCoreApplication::setOrganizationName(QStringLiteral("VCMI"));
	QCoreApplication::setApplicationName(QStringLiteral("VCMI High Resolution Generator"));
	QCoreApplication::setApplicationVersion(QStringLiteral("1.0"));
	QDir::setCurrent(QCoreApplication::applicationDirPath());

	CLauncherDirs::prepare();
	CConsoleHandler console;
	const QString logPath = HighResUi::applicationLogPath();
	CBasicLogConfigurator logConfigurator(
		qstringToPath(logPath),
		&console
	);
	logConfigurator.configureDefault();
	qInstallMessageHandler(qtMessageHandler);
	logGlobal->info(
		"Qt GUI starting: version=%s executable=%s",
		QCoreApplication::applicationVersion().toStdString(),
		QCoreApplication::applicationFilePath().toStdString()
	);
	logGlobal->debug(
		"Qt GUI bootstrap completed in %lld ms; working directory=%s; log file=%s",
		startupTimer.elapsed(),
		QDir::currentPath().toStdString(),
		logPath.toStdString()
	);
	logGlobal->trace(
		"Qt GUI command line: %s",
		QCoreApplication::arguments().join(QLatin1Char(' ')).toStdString()
	);
	HighResLocalization::initializeFromEnvironment(QCoreApplication::arguments());

	std::unique_ptr<QDialog> dialog;
	if(QCoreApplication::arguments().contains(QStringLiteral("--simple")))
	{
		QString error;
		if(!initializeVcmi(error))
		{
			QMessageBox::critical(
				nullptr,
				QCoreApplication::translate("HighResModDialog", "AI HD Tool (Generate HD Mod)"),
				QCoreApplication::translate("HighResModDialog", "Failed to initialize VCMI resources: %1").arg(error)
			);
			return 1;
		}
		dialog = std::make_unique<SimpleHighResDialog>();
	}
	else
	{
		auto highResDialog = std::make_unique<HighResModDialog>();
		HighResModDialog * dialogPointer = highResDialog.get();
		dialog = std::move(highResDialog);
		logGlobal->debug(
			"Scheduling VCMI initialization for the non-simple GUI in 50 ms"
		);
		QTimer::singleShot(
			50,
			dialogPointer,
			&HighResModDialog::initializeVcmi
		);
	}
	dialog->show();
	logGlobal->info(
		"Qt GUI window shown after %lld ms",
		startupTimer.elapsed()
	);
	const int result = app.exec();
	logGlobal->info(
		"Qt GUI event loop stopped with code %d after %lld ms",
		result,
		startupTimer.elapsed()
	);

	CResourceHandler::destroy();
	qInstallMessageHandler(nullptr);
	return result;
}
