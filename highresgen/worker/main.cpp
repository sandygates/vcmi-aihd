/*
 * main.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "../core/StdInc.h"

#include "../core/editors/cutout-boundary/CutoutBoundaryEditorServer.h"
#include "../core/generation/HighResModGenerator.h"

#include "../../lib/CConsoleHandler.h"
#include "../../lib/GameLibrary.h"
#include "../../lib/VCMIDirs.h"
#include "../../lib/filesystem/Filesystem.h"
#include "../../lib/logging/CBasicLogConfigurator.h"
#include "../../vcmiqt/launcherdirs.h"

#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextStream>
#include <QTimer>

#include <algorithm>
#include <cstdio>
#include <vector>

namespace
{
bool sameResource(const ResourcePath & lhs, const ResourcePath & rhs)
{
	return lhs.getType() == rhs.getType() && lhs.getName() == rhs.getName();
}

QString defaultRealEsrganModelDirectory()
{
	return QDir(QCoreApplication::applicationDirPath())
		.filePath(QStringLiteral("highres/realesrgan/models"));
}

HighResModGenerator::EAlgorithm parseAlgorithm(const QString & value)
{
	if(value.compare(QStringLiteral("diffbir"), Qt::CaseInsensitive) == 0)
		return HighResModGenerator::EAlgorithm::DIFFBIR;
	if(value.compare(QStringLiteral("diffbir-stable"), Qt::CaseInsensitive) == 0)
		return HighResModGenerator::EAlgorithm::DIFFBIR_STABLE;
	return HighResModGenerator::EAlgorithm::REALESRGAN;
}

HighResModGenerator::EFaceRestorationDevice parseFaceDevice(const QString & value)
{
	if(value.compare(QStringLiteral("cpu"), Qt::CaseInsensitive) == 0)
		return HighResModGenerator::EFaceRestorationDevice::CPU;
	if(value.compare(QStringLiteral("gpu"), Qt::CaseInsensitive) == 0)
		return HighResModGenerator::EFaceRestorationDevice::GPU;
	return HighResModGenerator::EFaceRestorationDevice::AUTO;
}

bool readResourcesFile(
	const QString & path,
	std::vector<ResourcePath> & resources,
	QString & error
)
{
	QFile file(path);
	if(!file.open(QIODevice::ReadOnly))
	{
		error = QStringLiteral("Failed to open resource list %1: %2").arg(path, file.errorString());
		return false;
	}

	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isArray())
	{
		error = QStringLiteral("Invalid resource list %1: %2").arg(path, parseError.errorString());
		return false;
	}

	for(const QJsonValue & value : document.array())
	{
		QString name;
		int type = static_cast<int>(EResType::IMAGE);
		if(value.isString())
		{
			name = value.toString();
		}
		else if(value.isObject())
		{
			const QJsonObject object = value.toObject();
			name = object.value(QStringLiteral("name")).toString();
			type = object.value(QStringLiteral("type")).toInt(type);
		}

		if(name.isEmpty())
		{
			error = QStringLiteral("Resource list %1 contains an entry without a name").arg(path);
			return false;
		}
		resources.emplace_back(name.toStdString(), static_cast<EResType>(type));
	}
	return true;
}

std::vector<ResourcePath> filterAffectedResources(
	const std::vector<ResourcePath> & affected,
	const QStringList & requested
)
{
	if(requested.isEmpty())
		return affected;

	std::vector<ResourcePath> result;
	for(const ResourcePath & resource : affected)
	{
		const QString name = QString::fromStdString(resource.getName());
		if(std::any_of(
			requested.begin(),
			requested.end(),
			[&name](const QString & candidate)
			{
				return candidate.trimmed().compare(name, Qt::CaseInsensitive) == 0;
			}
		))
		{
			result.push_back(resource);
		}
	}
	return result;
}

void writeEvent(const QJsonObject & event)
{
	const QByteArray line = QJsonDocument(event).toJson(QJsonDocument::Compact) + '\n';
	std::fwrite(line.constData(), 1, static_cast<size_t>(line.size()), stdout);
	std::fflush(stdout);
}
}

int main(int argc, char * argv[])
{
	QCoreApplication app(argc, argv);
	QCoreApplication::setApplicationName(QStringLiteral("VCMI High Resolution Generator Worker"));
	QCoreApplication::setApplicationVersion(QStringLiteral("1.0"));
	QDir::setCurrent(QCoreApplication::applicationDirPath());

	QCommandLineParser parser;
	parser.setApplicationDescription(
		QStringLiteral("Generates high-resolution VCMI assets and reports progress as JSON lines.")
	);
	parser.addHelpOption();
	parser.addVersionOption();

	const QCommandLineOption outputOption(
		{QStringLiteral("o"), QStringLiteral("output")},
		QStringLiteral("Generated mod directory."),
		QStringLiteral("directory")
	);
	const QCommandLineOption backendOption(
		QStringLiteral("model-dir"),
		QStringLiteral("Directory containing Real-ESRGAN model files."),
		QStringLiteral("directory"),
		defaultRealEsrganModelDirectory()
	);
	const QCommandLineOption algorithmOption(
		QStringLiteral("algorithm"),
		QStringLiteral("Generation algorithm: realesrgan, diffbir, or diffbir-stable."),
		QStringLiteral("algorithm"),
		QStringLiteral("realesrgan")
	);
	const QCommandLineOption scalesOption(
		QStringLiteral("scales"),
		QStringLiteral("Comma-separated output scales."),
		QStringLiteral("scales"),
		QStringLiteral("2,3,4")
	);
	const QCommandLineOption resourcesFileOption(
		QStringLiteral("resources-file"),
		QStringLiteral("JSON array of resources with name and type fields."),
		QStringLiteral("file")
	);
	const QCommandLineOption resourcesOption(
		QStringLiteral("resources"),
		QStringLiteral("Comma-separated cutout resource names."),
		QStringLiteral("resources")
	);
	const QCommandLineOption multithreadedOption(
		QStringLiteral("multithreaded"),
		QStringLiteral("Use multiple inference instances and CPU workers.")
	);
	const QCommandLineOption faceRestorationOption(
		QStringLiteral("face-restoration"),
		QStringLiteral("Apply GFPGAN restoration to large hero portraits.")
	);
	const QCommandLineOption faceRestorationDeviceOption(
		QStringLiteral("face-restoration-device"),
		QStringLiteral("Face restoration device: auto, cpu, or gpu."),
		QStringLiteral("device"),
		QStringLiteral("auto")
	);
	const QCommandLineOption faceRestorationModelOption(
		QStringLiteral("face-restoration-model"),
		QStringLiteral("Path to a GFPGAN ONNX model."),
		QStringLiteral("file")
	);
	const QCommandLineOption progressJsonOption(
		QStringLiteral("progress-json"),
		QStringLiteral("Write progress events as JSON lines to stdout.")
	);
	const QCommandLineOption cancelFileOption(
		QStringLiteral("cancel-file"),
		QStringLiteral("Stop generation when this file appears."),
		QStringLiteral("file")
	);
	const QCommandLineOption logFileOption(
		QStringLiteral("log-file"),
		QStringLiteral("Generation text log."),
		QStringLiteral("file")
	);
	const QCommandLineOption csvFileOption(
		QStringLiteral("csv-file"),
		QStringLiteral("Generation timing CSV."),
		QStringLiteral("file")
	);
	const QCommandLineOption listResourcesOption(
		QStringLiteral("list-resources"),
		QStringLiteral("Print cutout-affected resources and exit.")
	);
	const QCommandLineOption exportLowresOption(
		QStringLiteral("export-lowres"),
		QStringLiteral("Export cutout-affected low-resolution resources and exit."),
		QStringLiteral("directory")
	);
	const QCommandLineOption cutoutEditorOption(
		QStringLiteral("edit-cutout-boundaries"),
		QStringLiteral("Serve the cutout boundary editor and keep running until canceled.")
	);

	parser.addOption(outputOption);
	parser.addOption(backendOption);
	parser.addOption(algorithmOption);
	parser.addOption(scalesOption);
	parser.addOption(resourcesFileOption);
	parser.addOption(resourcesOption);
	parser.addOption(multithreadedOption);
	parser.addOption(faceRestorationOption);
	parser.addOption(faceRestorationDeviceOption);
	parser.addOption(faceRestorationModelOption);
	parser.addOption(progressJsonOption);
	parser.addOption(cancelFileOption);
	parser.addOption(logFileOption);
	parser.addOption(csvFileOption);
	parser.addOption(listResourcesOption);
	parser.addOption(exportLowresOption);
	parser.addOption(cutoutEditorOption);
	parser.process(app);

	QTextStream standardOutput(stdout);
	QTextStream standardError(stderr);
	const bool progressJson = parser.isSet(progressJsonOption);
	const auto fail = [&standardError, progressJson](const QString & message)
	{
		if(progressJson)
		{
			writeEvent({
				{QStringLiteral("type"), QStringLiteral("failed")},
				{QStringLiteral("message"), message}
			});
		}
		else
		{
			standardError << message << '\n';
			standardError.flush();
		}
		return 2;
	};

	std::vector<int> scales;
	for(const QString & token : parser.value(scalesOption).split(',', Qt::SkipEmptyParts))
	{
		bool valid = false;
		const int scale = token.trimmed().toInt(&valid);
		if(!valid
			|| std::find(
				   HighResModGenerator::supportedScales.begin(),
				   HighResModGenerator::supportedScales.end(),
				   scale
			   )
				== HighResModGenerator::supportedScales.end())
		{
			return fail(QStringLiteral("Unsupported output scale: %1").arg(token));
		}
		if(std::find(scales.begin(), scales.end(), scale) == scales.end())
			scales.push_back(scale);
	}
	if(scales.empty())
		return fail(QStringLiteral("At least one output scale is required."));

	CLauncherDirs::prepare();

	CConsoleHandler console;
	CBasicLogConfigurator logConfigurator(
		VCMIDirs::get().userLogsPath() / "VCMI_HighResGenerator_Worker_log.txt",
		&console
	);
	logConfigurator.configureDefault();

	try
	{
		initializeBaseFilesystem(false);
	}
	catch(const std::exception & exception)
	{
		return fail(QStringLiteral("Failed to initialize VCMI resources: %1").arg(exception.what()));
	}

	if(parser.isSet(cutoutEditorOption))
	{
		const QString editorModelDirectory = QDir::cleanPath(QDir(parser.value(backendOption)).absolutePath());
		CutoutBoundaryEditorServer editorServer(editorModelDirectory);
		QString error;
		if(!editorServer.start(error))
			return fail(QStringLiteral("Failed to start cutout boundary editor: %1").arg(error));
		standardOutput << QStringLiteral("Cutout boundary editor: %1\n").arg(editorServer.url().toString());
		standardOutput.flush();
		return app.exec();
	}

	std::vector<ResourcePath> affectedResources = HighResModGenerator::cutoutAffectedResources();
	const QStringList requestedResources = parser.value(resourcesOption).split(',', Qt::SkipEmptyParts);

	if(parser.isSet(listResourcesOption))
	{
		for(const ResourcePath & resource : filterAffectedResources(affectedResources, requestedResources))
			standardOutput << QString::fromStdString(resource.getName()) << '\n';
		CResourceHandler::destroy();
		return 0;
	}

	if(parser.isSet(exportLowresOption))
	{
		affectedResources = filterAffectedResources(affectedResources, requestedResources);
		if(affectedResources.empty())
			return fail(QStringLiteral("No requested cutout resources matched."));

		const QString exportDir = QDir::cleanPath(QDir(parser.value(exportLowresOption)).absolutePath());
		if(!QDir().mkpath(exportDir))
			return fail(QStringLiteral("Failed to create low-resolution export directory: %1").arg(exportDir));

		size_t resourceCount = 0;
		size_t frameCount = 0;
		bool exportComplete = true;
		for(const ResourcePath & resource : affectedResources)
		{
			QVector<QImage> frames;
			HighResModGenerator::ResourceInfo info;
			if(!HighResModGenerator::loadResourcePreview(resource, frames, info) || frames.empty())
			{
				standardError << QStringLiteral("Failed to decode %1\n").arg(QString::fromStdString(resource.getName()));
				exportComplete = false;
				continue;
			}

			QString resourceDirectory = QString::fromStdString(resource.getName());
			resourceDirectory.replace('/', '_');
			const QString directory = QDir(exportDir).filePath(resourceDirectory);
			if(!QDir().mkpath(directory))
			{
				standardError << QStringLiteral("Failed to create %1\n").arg(directory);
				exportComplete = false;
				continue;
			}
			for(size_t index = 0; index < static_cast<size_t>(frames.size()); ++index)
			{
				const QString path = QDir(directory).filePath(
					QStringLiteral("frame-%1.PNG").arg(index, 5, 10, QChar('0'))
				);
				if(!frames[static_cast<int>(index)].save(path, "PNG"))
				{
					standardError << QStringLiteral("Failed to save %1\n").arg(path);
					exportComplete = false;
					break;
				}
				++frameCount;
			}
			++resourceCount;
		}
		standardOutput << QStringLiteral("Exported low-resolution resources: %1 resources, %2 frames\n")
							  .arg(resourceCount)
							  .arg(frameCount);
		standardOutput.flush();
		CResourceHandler::destroy();
		return exportComplete ? 0 : 1;
	}

	if(!parser.isSet(outputOption))
		return fail(QStringLiteral("--output is required."));

	const QString outputDir = QDir::cleanPath(QDir(parser.value(outputOption)).absolutePath());
	if(!QDir().mkpath(outputDir) || !QDir().mkpath(QDir(outputDir).filePath(QStringLiteral("content"))))
		return fail(QStringLiteral("Failed to create output directory: %1").arg(outputDir));
	qputenv("VCMI_HD_MOD_OUTPUT_DIR", outputDir.toUtf8());

	try
	{
		auto library = std::make_unique<GameLibrary>();
		library->initializeFilesystem();
		library->initializeLibrary();
		setGameLibrary(std::move(library));
	}
	catch(const std::exception & exception)
	{
		return fail(QStringLiteral("Failed to initialize VCMI game data: %1").arg(exception.what()));
	}

	std::vector<ResourcePath> selectedResources;
	if(parser.isSet(resourcesFileOption))
	{
		QString error;
		if(!readResourcesFile(parser.value(resourcesFileOption), selectedResources, error))
			return fail(error);
	}
	else
	{
		selectedResources = filterAffectedResources(affectedResources, requestedResources);
	}
	if(selectedResources.empty())
		return fail(QStringLiteral("Select at least one resource."));

	const auto algorithm = parseAlgorithm(parser.value(algorithmOption));
	const QString modelDirectory = QDir::cleanPath(QDir(parser.value(backendOption)).absolutePath());
	const auto estimate = HighResModGenerator::estimateResources(
		selectedResources,
		algorithm,
		scales,
		parser.value(csvFileOption),
		parser.isSet(multithreadedOption)
	);

	HighResModGenerator generator;
	if(!parser.value(logFileOption).isEmpty() || !parser.value(csvFileOption).isEmpty())
		generator.beginSession(parser.value(logFileOption), parser.value(csvFileOption));

	if(progressJson)
	{
		QObject::connect(
			&generator,
			&HighResModGenerator::progress,
			&app,
			[&generator](int percent, const QString & status)
			{
				QJsonObject event{
					{QStringLiteral("type"), QStringLiteral("progress")},
					{QStringLiteral("percent"), percent},
					{QStringLiteral("status"), status}
				};
				writeEvent(event);
			}
		);
		QObject::connect(
			&generator,
			&HighResModGenerator::progressDetails,
			&app,
			[](int completed, int total, qint64 remainingMs, double acceleration)
			{
				QJsonObject event{
					{QStringLiteral("type"), QStringLiteral("progressDetails")},
					{QStringLiteral("completed"), completed},
					{QStringLiteral("total"), total},
					{QStringLiteral("remainingMs"), remainingMs},
					{QStringLiteral("acceleration"), acceleration}
				};
				writeEvent(event);
			}
		);
		QObject::connect(
			&generator,
			&HighResModGenerator::resourceGenerated,
			&app,
			[](const QString & resourceName, int resourceType, int scale)
			{
				writeEvent({
					{QStringLiteral("type"), QStringLiteral("resource")},
					{QStringLiteral("name"), resourceName},
					{QStringLiteral("resourceType"), resourceType},
					{QStringLiteral("scale"), scale}
				});
			}
		);
	}
	else
	{
		QObject::connect(
			&generator,
			&HighResModGenerator::progress,
			&app,
			[&standardOutput](int percent, const QString & status)
			{
				standardOutput << QStringLiteral("[%1%] %2\n").arg(percent).arg(status);
				standardOutput.flush();
			}
		);
	}

	QObject::connect(
		&generator,
		&HighResModGenerator::modInstalled,
		&app,
		[progressJson, &app](const QString & modId)
		{
			if(progressJson)
			{
				writeEvent({
					{QStringLiteral("type"), QStringLiteral("finished")},
					{QStringLiteral("mod"), modId}
				});
			}
			QTimer::singleShot(0, &app, [&app]() { app.exit(0); });
		}
	);
	QObject::connect(
		&generator,
		&HighResModGenerator::failed,
		&app,
		[progressJson, &app](const QString & message)
		{
			if(progressJson)
			{
				writeEvent({
					{QStringLiteral("type"), QStringLiteral("failed")},
					{QStringLiteral("message"), message}
				});
			}
			QTimer::singleShot(0, &app, [&app]() { app.exit(1); });
		}
	);
	QObject::connect(
		&generator,
		&HighResModGenerator::canceled,
		&app,
		[progressJson, &app]()
		{
			if(progressJson)
				writeEvent({{QStringLiteral("type"), QStringLiteral("canceled")}});
			QTimer::singleShot(0, &app, [&app]() { app.exit(130); });
		}
	);

	QTimer cancelTimer;
	const QString cancelFile = parser.value(cancelFileOption);
	if(!cancelFile.isEmpty())
	{
		QObject::connect(
			&cancelTimer,
			&QTimer::timeout,
			&app,
			[&generator, cancelFile]()
			{
				if(QFileInfo::exists(cancelFile))
					generator.cancel();
			}
		);
		cancelTimer.start(200);
	}

	HighResModGenerator::Options options;
	options.algorithm = algorithm;
	options.backendPath = modelDirectory;
	options.selectedResources = selectedResources;
	options.scales = scales;
	options.expectedDurationMs = estimate.estimatedMs;
	options.totalWorkload = estimate.totalWorkload;
	options.resourceWorkloads = estimate.resourceWorkloads;
	options.multithreaded = parser.isSet(multithreadedOption);
	options.faceRestoration = parser.isSet(faceRestorationOption);
	options.faceRestorationDevice = parseFaceDevice(parser.value(faceRestorationDeviceOption));
	options.faceRestorationModelPath = parser.value(faceRestorationModelOption);

	QTimer::singleShot(0, &app, [&generator, options]() { generator.start(options); });
	const int result = app.exec();
	setGameLibrary(nullptr);
	CResourceHandler::destroy();
	return result;
}
