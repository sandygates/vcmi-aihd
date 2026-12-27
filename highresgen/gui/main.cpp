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
#include <QIcon>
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
}

int main(int argc, char * argv[])
{
	QElapsedTimer startupTimer;
	startupTimer.start();
	QApplication app(argc, argv);
	app.setWindowIcon(HighResUi::applicationIcon());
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

	QString gameDataError;
	if(!HighResUi::ensureGameDataAvailable(gameDataError))
	{
		logGlobal->error(
			"Startup game data check failed after %lld ms: %s (userDataPath=%s)",
			startupTimer.elapsed(),
			gameDataError.toStdString(),
			VCMIDirs::get().userDataPath().string()
		);
		QMessageBox::critical(
			nullptr,
			QCoreApplication::translate("HighResModDialog", "AI HD Tool (Generate HD Mod)"),
			QCoreApplication::translate("HighResModDialog", "Failed to initialize VCMI resources: %1").arg(gameDataError)
		);
		CResourceHandler::destroy();
		qInstallMessageHandler(nullptr);
		return 1;
	}
	logGlobal->info(
		"Startup game data check passed in %lld ms",
		startupTimer.elapsed()
	);

	bool startInAdvancedMode = false;
	for(const QString & arg : QCoreApplication::arguments())
	{
		if(arg == QStringLiteral("--advanced"))
			startInAdvancedMode = true;
		else if(arg == QStringLiteral("--simple"))
			startInAdvancedMode = false;
	}

	auto dialog = std::make_unique<HighResModDialog>(nullptr, startInAdvancedMode);
	HighResModDialog * dialogPointer = dialog.get();
	logGlobal->debug(
		"Scheduling VCMI initialization in 50 ms (mode=%s)",
		startInAdvancedMode ? "advanced" : "simple"
	);
	QTimer::singleShot(
		50,
		dialogPointer,
		&HighResModDialog::initializeVcmi
	);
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
