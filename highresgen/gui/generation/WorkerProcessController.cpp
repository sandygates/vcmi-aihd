/*
 * WorkerProcessController.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "WorkerProcessController.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QTemporaryFile>
#include <QTimer>
#include <QUuid>

WorkerProcessController::WorkerProcessController(QObject * parent)
	: QObject(parent)
{
	connect(&process, &QProcess::readyReadStandardOutput, this, &WorkerProcessController::readStandardOutput);
	connect(&process, &QProcess::readyReadStandardError, this, &WorkerProcessController::readStandardError);
	connect(
		&process,
		qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
		this,
		&WorkerProcessController::processFinished
	);
	connect(
		&process,
		&QProcess::errorOccurred,
		this,
		[this](QProcess::ProcessError error)
		{
			if(error == QProcess::FailedToStart)
			{
				// A failed start can also produce finished; processFinished suppresses the duplicate result.
				startupFailed = true;
				emit generationFailed(tr("Failed to start the worker executable: %1").arg(process.errorString()));
			}
		}
	);
}

WorkerProcessController::~WorkerProcessController()
{
	if(isRunning())
	{
		cancel();
		if(!process.waitForFinished(5000))
			process.kill();
	}
	removeCancelFile();
}

QString WorkerProcessController::discoverExecutable()
{
	const QString configured = QSettings(QStringLiteral("VCMI"), QStringLiteral("HighResGenerator"))
								   .value(QStringLiteral("workerExecutable"))
								   .toString();
	if(QFileInfo(configured).isFile())
		return QFileInfo(configured).absoluteFilePath();

	const QString environmentPath = qEnvironmentVariable("VCMI_HIGH_RES_GENERATOR_WORKER").trimmed();
	if(QFileInfo(environmentPath).isFile())
		return QFileInfo(environmentPath).absoluteFilePath();

	const QDir applicationDir(QCoreApplication::applicationDirPath());
	const QStringList candidates = {
		applicationDir.filePath(QStringLiteral("vcmihighresgen_worker.exe")),
		applicationDir.filePath(QStringLiteral("highresgen/vcmihighresgen_worker.exe"))
	};
	for(const QString & candidate : candidates)
	{
		if(QFileInfo(candidate).isFile())
			return QFileInfo(candidate).absoluteFilePath();
	}
	return {};
}

QString WorkerProcessController::executablePath() const
{
	return executable;
}

void WorkerProcessController::setExecutablePath(const QString & path)
{
	if(path.trimmed().isEmpty())
	{
		executable.clear();
		return;
	}

	executable = QFileInfo(path).absoluteFilePath();
	QSettings(QStringLiteral("VCMI"), QStringLiteral("HighResGenerator"))
		.setValue(QStringLiteral("workerExecutable"), executable);
}

bool WorkerProcessController::isRunning() const
{
	return process.state() != QProcess::NotRunning;
}

bool WorkerProcessController::start(
	const HighResModGenerator::Options & options,
	const QString & outputDirectory,
	const QString & logPath,
	const QString & csvPath,
	QString & error
)
{
	if(!QFileInfo(executable).isFile())
	{
		error = tr("The high-resolution generator worker executable was not found.");
		return false;
	}

	if(resourceFile)
		resourceFile->deleteLater();
	resourceFile = new QTemporaryFile(
		QDir(QDir::tempPath()).filePath(QStringLiteral("vcmi-highres-resources-XXXXXX.json")),
		this
	);
	if(!resourceFile->open())
	{
		error = tr("Failed to create the worker resource list: %1").arg(resourceFile->errorString());
		return false;
	}

	QJsonArray selected;
	for(const ResourcePath & resource : options.selectedResources)
	{
		selected.append(QJsonObject{
			{QStringLiteral("name"), QString::fromStdString(resource.getName())},
			{QStringLiteral("type"), static_cast<int>(resource.getType())}
		});
	}
	resourceFile->write(QJsonDocument(selected).toJson(QJsonDocument::Compact));
	resourceFile->close();

	removeCancelFile();
	cancelFile = QDir(QDir::temp()).filePath(
		QStringLiteral("vcmi-highres-cancel-%1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces))
	);

	QStringList scales;
	for(int scale : options.scales)
		scales.push_back(QString::number(scale));

	QStringList arguments = {
		QStringLiteral("--output"), outputDirectory,
		QStringLiteral("--backend"), options.backendPath,
		QStringLiteral("--algorithm"), QStringLiteral("realesrgan"),
		QStringLiteral("--scales"), scales.join(QLatin1Char(',')),
		QStringLiteral("--resources-file"), resourceFile->fileName(),
		QStringLiteral("--progress-json"),
		QStringLiteral("--cancel-file"), cancelFile,
		QStringLiteral("--log-file"), logPath,
		QStringLiteral("--csv-file"), csvPath
	};
	if(options.multithreaded)
		arguments.push_back(QStringLiteral("--multithreaded"));
	if(options.faceRestoration)
	{
		arguments.push_back(QStringLiteral("--face-restoration"));
		arguments.push_back(QStringLiteral("--face-restoration-device"));
		arguments.push_back(HighResModGenerator::faceRestorationDeviceName(options.faceRestorationDevice).toLower());
		if(!options.faceRestorationModelPath.isEmpty())
		{
			arguments.push_back(QStringLiteral("--face-restoration-model"));
			arguments.push_back(options.faceRestorationModelPath);
		}
	}

	outputBuffer.clear();
	terminalEventReceived = false;
	cancellationRequested = false;
	startupFailed = false;
	process.setWorkingDirectory(QCoreApplication::applicationDirPath());
	process.start(executable, arguments);
	return true;
}

void WorkerProcessController::cancel()
{
	if(!isRunning())
		return;

	cancellationRequested = true;
	QFile file(cancelFile);
	if(file.open(QIODevice::WriteOnly))
		file.write("cancel\n");

	// Allow cooperative cleanup before forcing process termination.
	QTimer::singleShot(
		5000,
		this,
		[this]()
		{
			if(isRunning())
				process.kill();
		}
	);
}

void WorkerProcessController::readStandardOutput()
{
	outputBuffer += process.readAllStandardOutput();
	while(true)
	{
		const int newline = outputBuffer.indexOf('\n');
		if(newline < 0)
			break;

		const QByteArray line = outputBuffer.left(newline).trimmed();
		outputBuffer.remove(0, newline + 1);
		if(line.isEmpty())
			continue;

		QJsonParseError parseError;
		const QJsonDocument document = QJsonDocument::fromJson(line, &parseError);
		if(parseError.error == QJsonParseError::NoError && document.isObject())
			handleEvent(document.object());
		else
			emit logMessage(QString::fromUtf8(line));
	}
}

void WorkerProcessController::readStandardError()
{
	const QString output = QString::fromUtf8(process.readAllStandardError()).trimmed();
	if(!output.isEmpty())
		emit logMessage(output);
}

void WorkerProcessController::processFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
	readStandardOutput();
	readStandardError();
	removeCancelFile();

	// The worker normally reports its terminal event explicitly. This fallback covers
	// cancellation, crashes, and processes that exit without a JSON result.
	if(!terminalEventReceived && !startupFailed)
	{
		if(cancellationRequested)
			emit generationCanceled();
		else
			emit generationFailed(
				tr("The worker exited with code %1 without reporting a result (%2).\n%3")
					.arg(exitCode)
					.arg(exitStatus == QProcess::CrashExit ? tr("crashed") : tr("normal exit"))
					.arg(QString::fromUtf8(outputBuffer).trimmed())
			);
	}
	cancellationRequested = false;
	startupFailed = false;
	emit processStopped();
}

void WorkerProcessController::handleEvent(const QJsonObject & event)
{
	const QString type = event.value(QStringLiteral("type")).toString();
	if(type == QStringLiteral("progress"))
	{
		emit progressUpdated(event.value(QStringLiteral("percent")).toInt(), event.value(QStringLiteral("status")).toString());
		return;
	}
	if(type == QStringLiteral("progressDetails"))
	{
		emit progressDetailsUpdated(
			event.value(QStringLiteral("completed")).toInt(),
			event.value(QStringLiteral("total")).toInt(),
			event.value(QStringLiteral("remainingMs")).toVariant().toLongLong(),
			event.value(QStringLiteral("acceleration")).toDouble(-1.0)
		);
		return;
	}
	if(type == QStringLiteral("resource"))
	{
		emit resourceGenerated(
			event.value(QStringLiteral("name")).toString(),
			event.value(QStringLiteral("resourceType")).toInt(),
			event.value(QStringLiteral("scale")).toInt()
		);
		return;
	}
	if(type == QStringLiteral("log"))
	{
		emit logMessage(event.value(QStringLiteral("message")).toString());
		return;
	}
	if(type == QStringLiteral("finished"))
	{
		terminalEventReceived = true;
		emit generationFinished(event.value(QStringLiteral("mod")).toString());
		return;
	}
	if(type == QStringLiteral("failed"))
	{
		terminalEventReceived = true;
		emit generationFailed(event.value(QStringLiteral("message")).toString());
		return;
	}
	if(type == QStringLiteral("canceled"))
	{
		terminalEventReceived = true;
		emit generationCanceled();
	}
}

void WorkerProcessController::removeCancelFile()
{
	if(cancelFile.isEmpty())
		return;
	QFile::remove(cancelFile);
}
