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

#include "../common/HighResDialogHelpers.h"

#include "../../realesrgan_mvp/src/GenerationWorkerClient.h"
#include "../../realesrgan_mvp/src/PathUtils.h"

#include "../../../lib/filesystem/CInputStream.h"
#include "../../../lib/filesystem/Filesystem.h"
#include "../../../lib/filesystem/ISimpleResourceLoader.h"
#include "../../../lib/modding/ModScope.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QSet>
#include <QSettings>
#include <QStringList>
#include <QTemporaryDir>
#include <QTime>

#include <algorithm>
#include <filesystem>
#include <functional>
#include <limits>
#include <stdexcept>
#include <utility>

using namespace HighResUi;

namespace
{
class CallbackEventSink final : public HighResMvp::GenerationEventSink
{
public:
	using Callback = std::function<void(const HighResMvp::GenerationEvent &)>;

	explicit CallbackEventSink(Callback callback)
		: callback(std::move(callback))
	{}

	void report(const HighResMvp::GenerationEvent & event) override
	{
		callback(event);
	}

private:
	Callback callback;
};

QString withoutKnownImageSuffix(QString value)
{
	static const QStringList suffixes{
		QStringLiteral("pcx"),
		QStringLiteral("png"),
		QStringLiteral("jpg"),
		QStringLiteral("jpeg"),
		QStringLiteral("bmp"),
		QStringLiteral("tga"),
	};
	const QFileInfo info(value);
	if(suffixes.contains(info.suffix(), Qt::CaseInsensitive))
		value.chop(info.suffix().size() + 1);
	return value;
}

QString outputPathForResource(
	const ResourcePath & resource,
	HighResMvp::ManifestInputType type
)
{
	const QString name = QString::fromStdString(resource.getName());
	if(type == HighResMvp::ManifestInputType::ANIMATION)
		return name;

	const QString source = withoutKnownImageSuffix(name);
	if(source.startsWith(QStringLiteral("DATA/")))
		return QStringLiteral("DATA{scale}X/") + source.mid(5) + QStringLiteral(".PNG");
	if(source.startsWith(QStringLiteral("SPRITES/")))
		return QStringLiteral("SPRITES{scale}X/") + source.mid(8) + QStringLiteral(".PNG");
	return QStringLiteral("DATA{scale}X/") + QFileInfo(source).fileName() + QStringLiteral(".PNG");
}

QString inputSuffix(HighResMvp::ManifestInputType type)
{
	return type == HighResMvp::ManifestInputType::ANIMATION
		? QStringLiteral("def")
		: QStringLiteral("pcx");
}

QString algorithmLabel(HighResModGenerator::EAlgorithm algorithm)
{
	switch(algorithm)
	{
	case HighResModGenerator::EAlgorithm::REALESRGAN:
		return QStringLiteral("Real-ESRGAN");
	case HighResModGenerator::EAlgorithm::DIFFBIR:
		return QStringLiteral("DiffBIR 10-step");
	case HighResModGenerator::EAlgorithm::DIFFBIR_STABLE:
		return QStringLiteral("DiffBIR stable");
	case HighResModGenerator::EAlgorithm::XBRZ:
		return QStringLiteral("xBRZ");
	}
	return {};
}

HighResMvp::CategoryAlgorithm categoryAlgorithm(
	HighResModGenerator::EAlgorithm algorithm
)
{
	switch(algorithm)
	{
	case HighResModGenerator::EAlgorithm::REALESRGAN:
		return HighResMvp::CategoryAlgorithm::REALESRGAN;
	case HighResModGenerator::EAlgorithm::DIFFBIR:
		return HighResMvp::CategoryAlgorithm::DIFFBIR;
	default:
		throw std::invalid_argument("Unsupported generation algorithm.");
	}
}

std::filesystem::path environmentPath(const char * name)
{
	const QString value = qEnvironmentVariable(name).trimmed();
	return value.isEmpty()
		? std::filesystem::path()
		: std::filesystem::path(value.toStdWString());
}
}

WorkerProcessController::WorkerProcessController(QObject * parent)
	: QObject(parent)
{}

WorkerProcessController::~WorkerProcessController()
{
	cancellationRequested.store(true, std::memory_order_release);
	if(cancellation)
		cancellation->cancel();
	if(workerThread.joinable())
		workerThread.join();
}

QString WorkerProcessController::discoverExecutable()
{
	QSettings settings(QStringLiteral("VCMI"), QStringLiteral("HighResGenerator"));
	const QString configured = settings.value(QStringLiteral("coreExecutable")).toString();
	if(QFileInfo(configured).isFile())
		return QFileInfo(configured).absoluteFilePath();

	const QString legacyConfigured = settings.value(QStringLiteral("workerExecutable")).toString();
	if(QFileInfo(legacyConfigured).fileName().compare(
		   QStringLiteral("highres_realesrgan_core.exe"),
		   Qt::CaseInsensitive
	   ) == 0
		&& QFileInfo(legacyConfigured).isFile())
	{
		return QFileInfo(legacyConfigured).absoluteFilePath();
	}

	const QString environmentPath = qEnvironmentVariable("VCMI_HIGH_RES_REALESRGAN_CORE").trimmed();
	if(QFileInfo(environmentPath).isFile())
		return QFileInfo(environmentPath).absoluteFilePath();

	const QDir applicationDir(QCoreApplication::applicationDirPath());
	const QStringList candidates = {
		applicationDir.filePath(QStringLiteral("highres_realesrgan_core.exe")),
		applicationDir.filePath(QStringLiteral("highresgen/highres_realesrgan_core.exe"))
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
		.setValue(QStringLiteral("coreExecutable"), executable);
}

void WorkerProcessController::setMappings(
	std::vector<HighResMappingDefinition> mappings
)
{
	selectedMappings = std::move(mappings);
}

bool WorkerProcessController::isRunning() const
{
	return running.load(std::memory_order_acquire);
}

bool WorkerProcessController::start(
	const HighResModGenerator::Options & options,
	const QString & outputDirectory,
	const QString & logPath,
	const QString & csvPath,
	QString & error
)
{
	Q_UNUSED(csvPath)
	if(isRunning())
	{
		error = tr("The high-resolution generator core is already running.");
		return false;
	}
	if(!QFileInfo(executable).isFile())
	{
		error = tr("The high-resolution generator core executable was not found.");
		return false;
	}
	if(workerThread.joinable())
		workerThread.join();
	resetSession();
	lastPercent = 0;
	lastError.clear();
	sessionLogPath = logPath;
	cancellation = std::make_shared<HighResPipeline::CancellationToken>();
	resourcesByAssetId.clear();

	QDir outputRoot(outputDirectory);
	if(!outputRoot.mkpath(QStringLiteral(".")))
	{
		error = tr("Failed to create the output directory: %1").arg(outputDirectory);
		return false;
	}
	inputDirectory = std::make_unique<QTemporaryDir>(
		outputRoot.filePath(QStringLiteral(".vcmi-hd-input-XXXXXX"))
	);
	if(!inputDirectory->isValid())
	{
		error = tr("Failed to create temporary input files: %1").arg(inputDirectory->errorString());
		inputDirectory.reset();
		return false;
	}

	std::map<HighResModGenerator::EAlgorithm, HighResMvp::GenerationJob> jobs;
	std::map<
		HighResModGenerator::EAlgorithm,
		std::map<HighResModGenerator::EResourceCategory, size_t>
	> categoryIndexes;
	const auto makeJob = [this, &jobs, &options](HighResModGenerator::EAlgorithm algorithm)
		-> HighResMvp::GenerationJob &
	{
		auto existing = jobs.find(algorithm);
		if(existing != jobs.end())
			return existing->second;

		HighResMvp::GenerationJob job;
		job.baseDirectory = std::filesystem::path(inputDirectory->path().toStdWString());
		job.manifestVersion = 1;
		job.jobId = "vcmi-highres-ui";
		job.jobName = "VCMI high-resolution generation";
		job.output.directory =
			HighResModGenerator::generatedModPath(algorithm).toUtf8().toStdString();
		job.output.contentDirectory = "content";
		job.output.resume = true;
		job.output.overwrite = false;
		job.output.mod.id = HighResModGenerator::modId(algorithm).toStdString();
		job.output.mod.name =
			QStringLiteral("HD Graphics (%1)").arg(algorithmLabel(algorithm)).toStdString();
		job.output.mod.description = "Generated by the VCMI high-resolution generator.";
		job.output.mod.author = "VCMI";
		job.output.mod.version = "1.0";
		job.generation.scales = options.scales;
		job.generation.pipeline.upscale =
			algorithm == HighResModGenerator::EAlgorithm::REALESRGAN
			? HighResMvp::UpscaleMethod::REALESRGAN
			: HighResMvp::UpscaleMethod::NONE;
		job.generation.pipeline.reconstruct =
			algorithm == HighResModGenerator::EAlgorithm::DIFFBIR
			? HighResMvp::ReconstructMethod::DIFFBIR
			: HighResMvp::ReconstructMethod::NONE;
		job.generation.animations.enabled = true;
		job.generation.animations.writeLayouts = true;
		job.execution.continueOnError = true;
		job.execution.cacheMode = HighResMvp::CacheMode::REUSE;
		job.requiredCapabilities.emplace_back("png");
		if(algorithm == HighResModGenerator::EAlgorithm::REALESRGAN)
			job.requiredCapabilities.emplace_back("realesrgan");
		else if(algorithm == HighResModGenerator::EAlgorithm::DIFFBIR)
			job.requiredCapabilities.emplace_back("diffbir");
		return jobs.emplace(algorithm, std::move(job)).first->second;
	};

	const ISimpleResourceLoader * loader = CResourceHandler::get(ModScope::scopeBuiltin());
	if(loader == nullptr)
	{
		error = tr("The VCMI resource system is not initialized.");
		return false;
	}

	const std::vector<HighResMappingDefinition> mappingsToRun = selectedMappings;
	QSet<QString> mappingTargets;
	for(const HighResMappingDefinition & definition : mappingsToRun)
		mappingTargets.insert(resourceCacheKey(definition.target));

	const auto addCapability = [](HighResMvp::GenerationJob & job, const std::string & capability)
	{
		if(std::find(
			   job.requiredCapabilities.begin(),
			   job.requiredCapabilities.end(),
			   capability
		   ) == job.requiredCapabilities.end())
		{
			job.requiredCapabilities.push_back(capability);
		}
	};

	const auto stageResource = [
		this,
		&loader,
		&error
	](
		const ResourcePath & resource,
		HighResMvp::ManifestInputType type,
		const QString & assetId
	) -> bool
	{
		std::unique_ptr<CInputStream> stream = loader->load(resource);
		if(!stream)
		{
			error = tr("Failed to load selected resource: %1")
						.arg(QString::fromStdString(resource.getName()));
			return false;
		}
		const auto data = stream->readAll();
		if(data.second <= 0
			|| data.second > std::numeric_limits<int>::max())
		{
			error = tr("Selected resource has invalid size: %1")
						.arg(QString::fromStdString(resource.getName()));
			return false;
		}

		const QString inputPath = QDir(inputDirectory->path())
			.filePath(assetId + QLatin1Char('.') + inputSuffix(type));
		QFile input(inputPath);
		if(!input.open(QIODevice::WriteOnly))
		{
			error = tr("Failed to stage selected resource: %1").arg(input.errorString());
			return false;
		}
		if(input.write(reinterpret_cast<const char *>(data.first.get()), data.second)
			!= data.second)
		{
			error = tr("Failed to write staged resource: %1").arg(input.errorString());
			return false;
		}
		return true;
	};

	for(size_t index = 0; index < options.selectedResources.size(); ++index)
	{
		const ResourcePath & resource = options.selectedResources[index];
		if(mappingTargets.contains(resourceCacheKey(resource)))
			continue;
		const HighResMvp::ManifestInputType type =
			resource.getType() == EResType::ANIMATION
			? HighResMvp::ManifestInputType::ANIMATION
			: HighResMvp::ManifestInputType::IMAGE;
		const auto algorithmIt = options.resourceAlgorithms.find(resource);
		const HighResModGenerator::EAlgorithm algorithm =
			algorithmIt == options.resourceAlgorithms.end()
			? options.algorithm
			: algorithmIt->second;
		if(algorithm != HighResModGenerator::EAlgorithm::REALESRGAN
			&& algorithm != HighResModGenerator::EAlgorithm::DIFFBIR)
		{
			error = tr("The new generator core does not implement %1.")
						.arg(algorithmLabel(algorithm));
			return false;
		}

		HighResMvp::GenerationJob & job = makeJob(algorithm);
		if(type == HighResMvp::ManifestInputType::ANIMATION)
			addCapability(job, "def");

		const QString assetId = QStringLiteral("resource-%1").arg(index);
		if(!stageResource(resource, type, assetId))
			return false;

		const HighResModGenerator::EResourceCategory category =
			HighResModGenerator::categoryForResource(resource);
		auto & indexes = categoryIndexes[algorithm];
		auto categoryIt = indexes.find(category);
		if(categoryIt == indexes.end())
		{
			categoryIt = indexes.emplace(
				category,
				job.categories.size()
			).first;
			HighResMvp::ManifestCategory manifestCategory;
			manifestCategory.id = HighResModGenerator::categoryKey(category).toStdString();
			manifestCategory.algorithm = categoryAlgorithm(algorithm);
			job.categories.push_back(std::move(manifestCategory));
		}

		HighResMvp::ManifestInput inputDefinition;
		inputDefinition.id = assetId.toStdString();
		inputDefinition.source.path =
			(assetId + QLatin1Char('.') + inputSuffix(type)).toUtf8().toStdString();
		inputDefinition.type = type;
		inputDefinition.output =
			outputPathForResource(resource, type).toUtf8().toStdString();
		inputDefinition.scales = options.scales;
		job.categories[categoryIt->second].files.push_back(std::move(inputDefinition));
		resourcesByAssetId.emplace(
			assetId.toStdString(),
			ResourceMetadata{resource, type}
		);
	}

	struct MappingSourceState
	{
		size_t categoryIndex = 0;
		std::map<QString, std::string> fileIds;
	};
	std::map<HighResModGenerator::EAlgorithm, MappingSourceState> mappingSourceStates;
	size_t mappingSourceIndex = 0;

	for(const HighResMappingDefinition & definition : mappingsToRun)
	{
		if(definition.sources.empty())
		{
			error = tr("Selected mapping '%1' has no source resources.")
						.arg(definition.id);
			return false;
		}

		const auto algorithmIt = options.resourceAlgorithms.find(definition.target);
		const HighResModGenerator::EAlgorithm algorithm =
			algorithmIt == options.resourceAlgorithms.end()
			? options.algorithm
			: algorithmIt->second;
		if(algorithm != HighResModGenerator::EAlgorithm::REALESRGAN
			&& algorithm != HighResModGenerator::EAlgorithm::DIFFBIR)
		{
			error = tr("The new generator core does not implement %1.")
						.arg(algorithmLabel(algorithm));
			return false;
		}

		HighResMvp::GenerationJob & job = makeJob(algorithm);
		addCapability(job, "mapping");

		auto stateIt = mappingSourceStates.find(algorithm);
		if(stateIt == mappingSourceStates.end())
		{
			HighResMvp::ManifestCategory category;
			category.id = "mapping-sources";
			category.algorithm = HighResMvp::CategoryAlgorithm::SKIP;
			MappingSourceState state;
			state.categoryIndex = job.categories.size();
			job.categories.push_back(std::move(category));
			stateIt = mappingSourceStates.emplace(algorithm, std::move(state)).first;
		}
		MappingSourceState & sourceState = stateIt->second;

		HighResMvp::ManifestMapping mapping = definition.mapping;
		mapping.sources.clear();
		for(const HighResMappingSource & source : definition.sources)
		{
			if(source.type == HighResMvp::ManifestInputType::ANIMATION)
				addCapability(job, "def");
			const QString sourceKey = resourceCacheKey(source.resource);
			auto fileId = sourceState.fileIds.find(sourceKey);
			if(fileId == sourceState.fileIds.end())
			{
				const std::string assetId = "mapping-source-"
					+ std::to_string(mappingSourceIndex++);
				if(!stageResource(
					source.resource,
					source.type,
					QString::fromStdString(assetId)
				))
					return false;

				HighResMvp::ManifestInput inputDefinition;
				inputDefinition.id = assetId;
				inputDefinition.source.path =
					assetId + "." + inputSuffix(source.type).toStdString();
				inputDefinition.type = source.type;
				job.categories[sourceState.categoryIndex]
					.files.push_back(std::move(inputDefinition));
				fileId = sourceState.fileIds.emplace(
					sourceKey,
					assetId
				).first;
			}

			HighResMvp::ManifestMappingSource mappingSource;
			mappingSource.category = "mapping-sources";
			mappingSource.file = fileId->second;
			mappingSource.role = source.role;
			mappingSource.groupIndex = source.groupIndex;
			mappingSource.frameIndex = source.frameIndex;
			mapping.sources.push_back(std::move(mappingSource));
		}
		job.mappings.push_back(std::move(mapping));
		resourcesByAssetId.emplace(
			definition.mapping.id,
			ResourceMetadata{
				definition.target,
				HighResMvp::ManifestInputType::ANIMATION,
			}
		);
	}

	if(jobs.empty())
	{
		error = tr("No supported generation tasks were selected.");
		return false;
	}

	const std::filesystem::path workerPath = std::filesystem::path(
		QFileInfo(executable).absoluteFilePath().toStdWString()
	);
	const std::filesystem::path diffBirDirectory =
		environmentPath("VCMI_DIFFBIR_DIR");
	const std::filesystem::path diffBirPython =
		environmentPath("VCMI_DIFFBIR_PYTHON");
	std::vector<
		std::pair<HighResMvp::GenerationJob, HighResMvp::GenerationRunOptions>
	> runs;
	for(auto & [algorithm, job] : jobs)
	{
		HighResMvp::GenerationRunOptions runOptions;
		if(algorithm == HighResModGenerator::EAlgorithm::REALESRGAN)
		{
			runOptions.realEsrganPath = std::filesystem::path(
				QFileInfo(options.backendPath).absoluteFilePath().toStdWString()
			);
		}
		else if(algorithm == HighResModGenerator::EAlgorithm::DIFFBIR)
		{
			runOptions.diffBirDirectory = diffBirDirectory;
			runOptions.diffBirPython = diffBirPython;
		}
		runs.emplace_back(std::move(job), std::move(runOptions));
	}
	appendLog(tr("Starting %1").arg(
		QString::fromStdWString(workerPath.filename().wstring())
	));

	running.store(true, std::memory_order_release);
	cancellationRequested.store(false, std::memory_order_release);
	workerThread = std::thread(
		[
			this,
			runs = std::move(runs),
			workerPath = std::move(workerPath),
			cancellation = cancellation
		]() mutable
		{
			CallbackEventSink events([this](const HighResMvp::GenerationEvent & event)
			{
				QMetaObject::invokeMethod(
					this,
					[this, event]()
					{
						dispatchEvent(event);
					},
					Qt::QueuedConnection
				);
			});
			std::vector<HighResMvp::GenerationRunSummary> summaries;
			for(auto & [job, runOptions] : runs)
			{
				if(cancellation->isCancelled())
					break;
				try
				{
					HighResMvp::GenerationWorkerClient client(workerPath);
					summaries.push_back(
						client.run(job, runOptions, events, *cancellation)
					);
				}
				catch(const std::exception & exception)
				{
					events.report(HighResMvp::GenerationEvent{
						HighResMvp::GenerationEventKind::ERROR_MESSAGE,
						"Setup",
						{},
						exception.what(),
					});
					HighResMvp::GenerationRunSummary summary;
					summary.exitCode = 1;
					summary.modId = job.output.mod.id;
					summaries.push_back(std::move(summary));
				}
			}
			QMetaObject::invokeMethod(
				this,
				[this, summaries = std::move(summaries)]()
				{
					finishRun(summaries);
				},
				Qt::QueuedConnection
			);
		}
	);
	return true;
}

void WorkerProcessController::cancel()
{
	if(!isRunning())
		return;
	cancellationRequested.store(true, std::memory_order_release);
	if(cancellation)
		cancellation->cancel();
	appendLog(tr("Cancellation requested."));
}

void WorkerProcessController::dispatchEvent(const HighResMvp::GenerationEvent & event)
{
	const QString message = QString::fromStdString(event.message);
	switch(event.kind)
	{
	case HighResMvp::GenerationEventKind::PROGRESS:
	{
		const bool overall = event.stage == "Run" || event.stage == "Pack";
		if(overall && event.total > 0)
		{
			lastPercent = static_cast<int>(
				std::clamp<size_t>(event.completed * 100 / event.total, 0, 100)
			);
			emit progressDetailsUpdated(
				static_cast<int>(event.completed),
				static_cast<int>(event.total),
				event.estimatedRemainingMs.value_or(-1),
				-1.0
			);
		}
		QString status = QString::fromStdString(event.stage);
		if(!event.assetId.empty())
			status += QStringLiteral(": ") + QString::fromStdString(event.assetId);
		if(event.estimatedRemainingMs)
		{
			status += tr(" | remaining %1")
						  .arg(QTime::fromMSecsSinceStartOfDay(
								  static_cast<int>(std::min<int64_t>(
									  *event.estimatedRemainingMs,
									  24LL * 60 * 60 * 1000
								  ))
							  ).toString(QStringLiteral("HH:mm:ss")));
		}
		emit progressUpdated(lastPercent, status);
		break;
	}
	case HighResMvp::GenerationEventKind::RESOURCE_GENERATED:
	{
		const auto it = resourcesByAssetId.find(sourceAssetId(event.assetId).toStdString());
		if(it != resourcesByAssetId.end())
		{
			emit resourceGenerated(
				QString::fromStdString(it->second.resource.getName()),
				static_cast<int>(it->second.resource.getType()),
				event.scale
			);
		}
		appendLog(tr("Generated: %1")
					  .arg(QString::fromStdString(event.outputPath)));
		break;
	}
	case HighResMvp::GenerationEventKind::SKIPPED:
		appendLog(tr("Skipped: %1 (%2)")
					  .arg(QString::fromStdString(event.outputPath), message));
		break;
	case HighResMvp::GenerationEventKind::WARNING:
		emit logMessage(tr("Warning: %1").arg(message));
		appendLog(tr("Warning: %1").arg(message));
		break;
	case HighResMvp::GenerationEventKind::ERROR_MESSAGE:
		lastError = message;
		emit logMessage(tr("Error: %1").arg(message));
		appendLog(tr("Error: %1").arg(message));
		break;
	case HighResMvp::GenerationEventKind::LOG:
		emit logMessage(message);
		appendLog(message);
		break;
	}
}

void WorkerProcessController::finishRun(
	const std::vector<HighResMvp::GenerationRunSummary> & summaries
)
{
	running.store(false, std::memory_order_release);
	if(workerThread.joinable())
		workerThread.join();

	size_t generated = 0;
	size_t skipped = 0;
	size_t failed = 0;
	bool cancelled = cancellationRequested.load(std::memory_order_acquire);
	bool allSucceeded = !summaries.empty();
	QStringList modIds;
	for(const HighResMvp::GenerationRunSummary & summary : summaries)
	{
		generated += summary.generated;
		skipped += summary.skipped;
		failed += summary.failed;
		cancelled = cancelled || summary.cancelled;
		allSucceeded = allSucceeded && summary.exitCode == 0 && !summary.cancelled;
		if(!summary.modId.empty())
		{
			const QString modId = QString::fromStdString(summary.modId);
			if(!modIds.contains(modId))
				modIds.push_back(modId);
		}
	}
	const QString joinedModIds = modIds.join(QStringLiteral(", "));

	if(cancelled)
	{
		appendLog(tr("Canceled."));
		emit generationCanceled();
	}
	else if(allSucceeded)
	{
		appendLog(tr("Finished: %1 generated, %2 skipped, %3 failed")
					  .arg(generated)
					  .arg(skipped)
					  .arg(failed));
		emit generationFinished(joinedModIds);
	}
	else
	{
		const QString failure = lastError.isEmpty()
			? tr("The high-resolution generator core reported %1 failed task(s).").arg(failed)
			: lastError;
		appendLog(failure);
		emit generationFailed(failure);
	}
	emit processStopped();
	inputDirectory.reset();
	cancellationRequested.store(false, std::memory_order_release);
}

void WorkerProcessController::appendLog(const QString & message)
{
	if(sessionLogPath.isEmpty() || message.isEmpty())
		return;
	QDir().mkpath(QFileInfo(sessionLogPath).absolutePath());
	QFile log(sessionLogPath);
	if(!log.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
		return;
	log.write(message.toUtf8());
	log.write("\n");
}

void WorkerProcessController::resetSession()
{
	inputDirectory.reset();
	cancellation.reset();
	resourcesByAssetId.clear();
	sessionLogPath.clear();
}

QString WorkerProcessController::sourceAssetId(const std::string & requestId) const
{
	const QString value = QString::fromStdString(requestId);
	const int separator = value.indexOf(QChar(' '));
	return separator < 0 ? value : value.left(separator);
}
