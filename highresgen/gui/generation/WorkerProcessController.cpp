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

#include "../../core/generation/HighResAlgorithmCatalog.h"
#include "../../realesrgan_mvp/src/GenerationWorkerClient.h"
#include "../../realesrgan_mvp/src/Manifest.h"
#include "../../realesrgan_mvp/src/PathUtils.h"
#include "../../realesrgan_mvp/src/SpecializedMapping.h"

#include "../../../lib/filesystem/CArchiveLoader.h"
#include "../../../lib/filesystem/CZipLoader.h"
#include "../../../lib/filesystem/Filesystem.h"
#include "../../../lib/filesystem/ISimpleResourceLoader.h"
#include "../../../lib/modding/ModScope.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QMetaObject>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QStringList>
#include <QTime>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <functional>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>

using namespace HighResUi;

namespace
{
class CallbackEventSink final : public HighResMvp::GenerationEventSink
{
public:
	using Callback = std::function<void(const HighResMvp::GenerationEvent &)>;
	using OutputCompletedCallback = std::function<void(const std::string &, bool)>;

	explicit CallbackEventSink(
		Callback callback,
		std::atomic<qint64> * generatedCounter = nullptr,
		OutputCompletedCallback outputCompleted = {}
	)
		: callback(std::move(callback))
		, generatedCounter(generatedCounter)
		, outputCompleted(std::move(outputCompleted))
	{}

	void report(const HighResMvp::GenerationEvent & event) override
	{
		using Clock = std::chrono::steady_clock;
		const auto now = Clock::now();
		if(event.kind == HighResMvp::GenerationEventKind::PROGRESS)
		{
			// Overall run progress and per-stage progress must not share one throttle timer:
			// per-stage events report 1/1 right before Run updates and would starve Run updates.
			const bool overall =
				event.stage == "Run" || event.stage == "Pack";
			if(overall)
			{
				const bool boundaryProgress =
					event.stage == "Pack"
					|| event.completed == 0
					|| (event.total > 0 && event.completed >= event.total);
				if(!boundaryProgress
					&& lastOverallProgress
					&& now - *lastOverallProgress < std::chrono::milliseconds(100))
				{
					return;
				}
				lastOverallProgress = now;
			}
			else
			{
				if(lastStageProgress
					&& now - *lastStageProgress < std::chrono::milliseconds(100))
				{
					return;
				}
				lastStageProgress = now;
			}
		}
		else if(
			event.kind == HighResMvp::GenerationEventKind::RESOURCE_GENERATED
			|| event.kind == HighResMvp::GenerationEventKind::SKIPPED
		)
		{
			const bool skipped =
				event.kind == HighResMvp::GenerationEventKind::SKIPPED;
			if(!skipped && generatedCounter != nullptr)
			{
				generatedCounter->fetch_add(1, std::memory_order_relaxed);
			}
			if(outputCompleted)
				outputCompleted(event.assetId, skipped);
			// The core already persisted these events to the pipeline log and CSV.
			// Forwarding every animation frame would flood the GUI event loop.
			return;
		}
		callback(event);
	}

private:
	Callback callback;
	std::atomic<qint64> * generatedCounter = nullptr;
	OutputCompletedCallback outputCompleted;
	std::optional<std::chrono::steady_clock::time_point> lastOverallProgress;
	std::optional<std::chrono::steady_clock::time_point> lastStageProgress;
};

std::string manifestSourcePath(const boost::filesystem::path & path)
{
	const QString absolute = QFileInfo(
		QString::fromStdWString(path.wstring())
	).absoluteFilePath();
	return absolute.toUtf8().toStdString();
}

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

QString algorithmLabel(HighResModGenerator::EAlgorithm algorithm)
{
	return HighResGeneration::algorithmDisplayName(algorithm);
}

QString generatedSchemePathForPack(const QString & packPath)
{
	return QFileInfo(packPath).dir().filePath(
		QString::fromLatin1(
			HighResGeneration::generatedSchemeMetadataFileName
		)
	);
}

std::optional<HighResModGenerator::EAlgorithm> readGeneratedSchemeForPack(
	const QString & packPath
)
{
	const QString path = generatedSchemePathForPack(packPath);
	if(!QFileInfo::exists(path))
		return HighResModGenerator::EAlgorithm::REALESRGAN;

	QFile file(path);
	if(!file.open(QIODevice::ReadOnly))
		return std::nullopt;
	QJsonParseError error{};
	const QJsonDocument document = QJsonDocument::fromJson(
		file.readAll(),
		&error
	);
	if(error.error != QJsonParseError::NoError || !document.isObject())
		return std::nullopt;
	return HighResGeneration::algorithmFromKey(
		document.object().value(QStringLiteral("algorithm")).toString()
	);
}

bool writeGeneratedSchemeForPack(
	const QString & packPath,
	HighResModGenerator::EAlgorithm algorithm
)
{
	const QString path = generatedSchemePathForPack(packPath);
	QDir().mkpath(QFileInfo(path).absolutePath());
	QSaveFile file(path);
	if(!file.open(QIODevice::WriteOnly))
		return false;
	const QByteArray data = QJsonDocument(
		QJsonObject{
			{
				QStringLiteral("algorithm"),
				HighResGeneration::algorithmKey(algorithm),
			},
		}
	).toJson(QJsonDocument::Compact) + '\n';
	return file.write(data) == data.size() && file.commit();
}

HighResMvp::CategoryAlgorithm categoryAlgorithm(
	HighResModGenerator::EAlgorithm algorithm
)
{
	if(algorithm == HighResModGenerator::EAlgorithm::SEEDVR2_3B)
		return HighResMvp::CategoryAlgorithm::SEEDVR2_3B;
	if(algorithm == HighResModGenerator::EAlgorithm::KANDINSKY_IMAGESR_20_FLASH)
		return HighResMvp::CategoryAlgorithm::KANDINSKY_IMAGESR_20_FLASH;
	if(algorithm == HighResModGenerator::EAlgorithm::GFPGAN)
		return HighResMvp::CategoryAlgorithm::GFPGAN;
	if(algorithm == HighResModGenerator::EAlgorithm::TERRAIN_SEAM_HD)
		return HighResMvp::CategoryAlgorithm::TERRAIN_SEAM_HD;
	if(HighResGeneration::isAiUpscalerAlgorithm(algorithm))
		return HighResMvp::CategoryAlgorithm::REALESRGAN;
	throw std::invalid_argument("Unsupported generation algorithm.");
}

bool pruneGeneratedSubmodDirectories(
	const QString & outputDirectory,
	const std::set<QString> & sourceModOutputDirectories,
	QString & error
)
{
	struct ExpectedDirectory
	{
		std::map<QString, ExpectedDirectory> children;
	};
	ExpectedDirectory expected;
	for(const QString & sourceDirectory : sourceModOutputDirectories)
	{
		const QStringList parts = QDir::fromNativeSeparators(sourceDirectory)
			.split(QLatin1Char('/'), Qt::SkipEmptyParts);
		if(parts.size() < 2
			|| parts[0].compare(QStringLiteral("mods"), Qt::CaseInsensitive) != 0)
			continue;

		ExpectedDirectory * node = &expected;
		for(size_t index = 1; index < parts.size(); ++index)
			node = &node->children[parts[index].toCaseFolded()];
	}

	std::function<bool(const QDir &, const ExpectedDirectory &)> pruneDirectory;
	pruneDirectory = [
		&pruneDirectory,
		&error
	](const QDir & directory, const ExpectedDirectory & expectedNode)
	{
		for(const QFileInfo & child : directory.entryInfoList(
			QDir::Dirs | QDir::NoDotAndDotDot,
			QDir::Name
		))
		{
			const auto expectedChild =
				expectedNode.children.find(child.fileName().toCaseFolded());
			if(expectedChild != expectedNode.children.end())
			{
				if(!pruneDirectory(QDir(child.absoluteFilePath()), expectedChild->second))
					return false;
				continue;
			}

			logGlobal->info(
				"HD generator: removing stale generated submod %s",
				child.absoluteFilePath().toStdString()
			);
			if(!QDir(child.absoluteFilePath()).removeRecursively())
			{
				error = WorkerProcessController::tr(
					"Failed to remove the outdated generated submod: %1"
				)
					.arg(child.absoluteFilePath());
				return false;
			}
		}
		return true;
	};

	QFileInfoList modsDirectories;
	const QDir outputRoot(outputDirectory);
	for(const QFileInfo & directory : outputRoot.entryInfoList(
		QDir::Dirs | QDir::NoDotAndDotDot,
		QDir::Name
	))
	{
		if(directory.fileName().compare(QStringLiteral("mods"), Qt::CaseInsensitive) == 0)
			modsDirectories.push_back(directory);
	}
	if(modsDirectories.empty())
		return true;

	for(const QFileInfo & modsDirectory : modsDirectories)
	{
		if(!pruneDirectory(QDir(modsDirectory.absoluteFilePath()), expected))
			return false;
	}
	return true;
}

}

WorkerProcessController::WorkerProcessController(QObject * parent)
	: QObject(parent)
{}

bool WorkerProcessController::repairGeneratedModStructure(
	const QString & outputDirectory,
	const std::set<QString> & sourceModOutputDirectories,
	QString & error
)
{
	return pruneGeneratedSubmodDirectories(
		outputDirectory,
		sourceModOutputDirectories,
		error
	);
}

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

qint64 WorkerProcessController::generatedOutputCount() const
{
	return generatedOutputs.load(std::memory_order_relaxed);
}

qint64 WorkerProcessController::cacheFileCount() const
{
	return liveCacheFileCount.load(std::memory_order_relaxed);
}

qint64 WorkerProcessController::cacheSizeBytes() const
{
	return liveCacheSizeBytes.load(std::memory_order_relaxed);
}

bool WorkerProcessController::start(
	const HighResModGenerator::Options & options,
	const QString & outputDirectory,
	const QString & outputModId,
	const QString & logPath,
	const QString & csvPath,
	QString & error
)
{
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
	selectedScaleCount = static_cast<int>(options.scales.size());
	cancellation = std::make_shared<HighResPipeline::CancellationToken>();
	resourcesByAssetId.clear();
	completedScalesByAssetId.clear();
	completedResourceIds.clear();
	completedResourceUnits = 0;
	totalResourceUnits = 0;
	liveCacheFileCount.store(0, std::memory_order_relaxed);
	liveCacheSizeBytes.store(0, std::memory_order_relaxed);
	std::optional<HighResMvp::GenerationProcessingConfig> processingConfig;
	if(!options.configDirectory.trimmed().isEmpty())
	{
		const QString path = resolveDefaultProcessingFilePath(options.configDirectory);
		if(!path.isEmpty() && QFileInfo(path).isFile())
		{
			try
			{
				processingConfig = HighResMvp::loadProcessingConfig(
					std::filesystem::path(path.toStdWString())
				);
			}
			catch(const std::exception & exception)
			{
				error = tr("Failed to load processing configuration %1: %2")
					.arg(path, QString::fromUtf8(exception.what()));
				return false;
			}
		}
	}
	const ISimpleResourceLoader * loader =
		CResourceHandler::get(ModScope::scopeBuiltin());
	if(loader == nullptr)
	{
		error = tr("The VCMI resource system is not initialized.");
		return false;
	}

	QStringList outputDirectories{outputDirectory};
	for(const auto & [algorithm, directory] : options.algorithmOutputModDirectories)
	{
		Q_UNUSED(algorithm);
		if(!outputDirectories.contains(directory))
			outputDirectories.push_back(directory);
	}
	for(const QString & directory : outputDirectories)
	{
		QDir targetRoot(directory);
		if(!targetRoot.mkpath(QStringLiteral(".")))
		{
			error = tr("Failed to create the output directory: %1").arg(directory);
			return false;
		}
		if(!options.resourceOutputModDirectories.empty())
		{
			QString cleanupError;
			if(!repairGeneratedModStructure(
				   targetRoot.absolutePath(),
				   options.sourceModOutputDirectories,
				   cleanupError
			   ))
			{
				error = cleanupError;
				return false;
			}
		}
	}
	running.store(true, std::memory_order_release);
	cancellationRequested.store(false, std::memory_order_release);
	const QString corePath = executable;
	workerThread = std::thread(
		[
			this,
			options,
			outputDirectory,
			logPath,
			csvPath,
			corePath,
			loader,
			outputModId,
			mappings = selectedMappings,
			processingConfig,
			cancellation = cancellation
		]() mutable
		{
			std::map<HighResModGenerator::EAlgorithm, HighResMvp::GenerationJob> jobs;
			std::map<
				HighResModGenerator::EAlgorithm,
				std::map<HighResGeneration::ResourceCategoryPath, size_t>
			> categoryIndexes;
			std::map<std::string, ResourceMetadata> preparedResources;
			qint64 preparedResourceUnits = 0;

			const auto failPreparation = [this](QString message)
			{
				logGlobal->error(
					"HD generation preparation failed: %s",
					message.toStdString()
				);
				QMetaObject::invokeMethod(
					this,
					[this, message = std::move(message)]() mutable
					{
						lastError = message;
						emit logMessage(tr("Error: %1").arg(message));
					},
					Qt::QueuedConnection
				);
				HighResMvp::GenerationRunSummary summary;
				summary.exitCode = 1;
				QMetaObject::invokeMethod(
					this,
					[this, summary = std::move(summary)]() mutable
					{
						finishRun({summary});
					},
					Qt::QueuedConnection
				);
			};

			const auto cancelPreparation = [this]()
			{
				HighResMvp::GenerationRunSummary summary;
				summary.exitCode = 130;
				summary.cancelled = true;
				QMetaObject::invokeMethod(
					this,
					[this, summary = std::move(summary)]() mutable
					{
						finishRun({summary});
					},
					Qt::QueuedConnection
				);
			};

			const auto realEsrganModelDirectoryForJob =
				[&options]() -> QString
			{
				const auto configured =
					options.algorithmBackendPaths.find(
						HighResModGenerator::EAlgorithm::REALESRGAN
					);
				if(configured != options.algorithmBackendPaths.end()
					&& !configured->second.isEmpty())
				{
					return configured->second;
				}
				return options.backendPath;
			};
			const auto gfpganModelDirectoryForJob =
				[&options]() -> QString
			{
				const auto configured =
					options.algorithmBackendPaths.find(
						HighResModGenerator::EAlgorithm::GFPGAN
					);
				return configured == options.algorithmBackendPaths.end()
					? QString{}
					: configured->second;
			};

			std::map<HighResModGenerator::EAlgorithm, qint64> batchWeightsUs;
			std::map<
				HighResModGenerator::EAlgorithm,
				std::unordered_map<std::string, BatchEtaAssetState>
			> batchAssetEtas;
			struct TargetInstanceKey
			{
				ResourcePath resource;
				size_t sourceIndex = 0;

				bool operator<(const TargetInstanceKey & other) const
				{
					if(resource != other.resource)
						return resource < other.resource;
					return sourceIndex < other.sourceIndex;
				}
			};
			struct MappingWeightEntry
			{
				std::string mappingId;
				qint64 frames = 1;
			};
			std::map<TargetInstanceKey, std::string> fileAssetIdsByTarget;
			std::map<TargetInstanceKey, std::vector<MappingWeightEntry>>
				mappingsByTarget;

			try
			{
				struct CategoryTarget
				{
					HighResGeneration::ResourceCategoryPath key;
					QString outputDirectory;
					bool mirrorSourceMod = false;
				};
				const auto categoryTargetForResource = [
					&options
				](
					const ResourcePath & resource,
					const QString * sourceOutputDirectory
				)
				{
					if(sourceOutputDirectory != nullptr)
					{
						return CategoryTarget{
							{
								QStringLiteral("@source-mod"),
								*sourceOutputDirectory,
							},
							*sourceOutputDirectory,
							true,
						};
					}

					const auto outputDirectory =
						options.resourceOutputModDirectories.find(resource);
					if(outputDirectory != options.resourceOutputModDirectories.end())
					{
						return CategoryTarget{
							{
								QStringLiteral("@source-mod"),
								outputDirectory->second,
							},
							outputDirectory->second,
							true,
						};
					}

					const auto categoryPath = options.resourceCategoryPaths.find(resource);
					if(categoryPath != options.resourceCategoryPaths.end())
						return CategoryTarget{
							categoryPath->second,
							{},
							false,
						};
					return CategoryTarget{
						{
							HighResModGenerator::categoryKey(
								HighResModGenerator::categoryForResource(resource)
							),
						},
						{},
						false,
					};
				};
				const auto ensureCategory = [
					&categoryIndexes
				](
					HighResMvp::GenerationJob & job,
					HighResModGenerator::EAlgorithm algorithm,
					const CategoryTarget & target
				) -> size_t
				{
					auto & indexes = categoryIndexes[algorithm];
					auto categoryIt = indexes.find(target.key);
					if(categoryIt != indexes.end())
						return categoryIt->second;

					const bool rootCategory =
						!target.mirrorSourceMod && target.key.empty();
					const QString categoryId = target.mirrorSourceMod
						? target.outputDirectory.isEmpty()
							? QStringLiteral("root")
							: target.outputDirectory
						: rootCategory
							? QStringLiteral("root")
							: categoryPathDisplayName(target.key);
					const QString packPath = target.mirrorSourceMod
						? target.outputDirectory.isEmpty()
							? QStringLiteral("content.zip")
							: target.outputDirectory + QStringLiteral("/content.zip")
						: categoryPathPackPath(target.key);
					HighResMvp::ManifestCategory manifestCategory;
					manifestCategory.id = categoryId.toStdString();
					manifestCategory.algorithm = categoryAlgorithm(algorithm);
					manifestCategory.pack = HighResMvp::ManifestPack{
						packPath.toStdString(),
						HighResMvp::ArchiveFormat::ZIP,
						true,
					};
					const size_t index = job.categories.size();
					job.categories.push_back(std::move(manifestCategory));
					indexes.emplace(target.key, index);
					return index;
				};
				const auto makeJob = [
					&jobs,
					&options,
					&outputDirectory,
					&outputModId,
					&processingConfig,
					&realEsrganModelDirectoryForJob,
					&gfpganModelDirectoryForJob
				](HighResModGenerator::EAlgorithm algorithm)
					-> HighResMvp::GenerationJob &
				{
					auto existing = jobs.find(algorithm);
					if(existing != jobs.end())
						return existing->second;

					HighResMvp::GenerationJob job;
					const QString jobDirectory = options.algorithmOutputModDirectories.contains(
						algorithm
					)
						? options.algorithmOutputModDirectories.at(algorithm)
						: outputDirectory;
					const QString jobModId = options.algorithmOutputModIds.contains(algorithm)
						? options.algorithmOutputModIds.at(algorithm)
						: outputModId;
					job.baseDirectory = std::filesystem::path(
						QDir(jobDirectory).absolutePath().toStdWString()
					);
					job.manifestVersion = 1;
					job.jobId = "vcmi-highres-ui";
					job.jobName = "VCMI high-resolution generation";
					job.output.directory = ".";
					job.output.contentDirectory = "content";
					job.output.resume = true;
					job.output.overwrite = false;
					job.output.mod.id = jobModId.toStdString();
					job.output.mod.name = jobModId.toStdString();
					job.output.mod.description = "Generated by the VCMI high-resolution generator.";
					job.output.mod.author = "VCMI";
					job.output.mod.version = "1.0";
					job.generation.scales = options.scales;
					const bool terrainSeam =
						algorithm
						== HighResModGenerator::EAlgorithm::TERRAIN_SEAM_HD;
					const bool seedVr2 =
						algorithm
						== HighResModGenerator::EAlgorithm::SEEDVR2_3B;
					const bool kandinskyFlash =
						algorithm
						== HighResModGenerator::EAlgorithm::KANDINSKY_IMAGESR_20_FLASH;
					job.generation.pipeline.upscale = terrainSeam
						? HighResMvp::UpscaleMethod::NONE
						: kandinskyFlash
							? HighResMvp::UpscaleMethod::KANDINSKY_IMAGESR_20_FLASH
							: seedVr2
								? HighResMvp::UpscaleMethod::SEEDVR2
								: HighResMvp::UpscaleMethod::REALESRGAN;
					job.generation.pipeline.reconstruct =
						HighResMvp::ReconstructMethod::NONE;
					if(seedVr2 || kandinskyFlash)
					{
						// Diffusion upscaler output is written directly in full 8-bit color without denoising.
						job.generation.quantization.mode =
							HighResMvp::QuantizationMode::NONE;
						job.generation.quantization.bits = 8;
						job.generation.denoise.enabled = false;
					}
					else if(processingConfig)
					{
						if(processingConfig->quantization)
						{
							job.generation.quantization =
								*processingConfig->quantization;
						}
						if(processingConfig->denoise)
						{
							job.generation.denoise =
								*processingConfig->denoise;
						}
					}
					job.generation.realesrgan.model =
						"realesrgan-x4plus";
					if(!options.imageRefineComfyDirectory.isEmpty())
					{
						job.generation.imageRefine.comfyDir =
							QDir::cleanPath(options.imageRefineComfyDirectory)
								.toUtf8()
								.toStdString();
					}
					if(!options.imageRefinePythonExecutable.isEmpty())
					{
						job.generation.imageRefine.pythonExecutable =
							QDir::cleanPath(options.imageRefinePythonExecutable)
								.toUtf8()
								.toStdString();
					}
					if(!options.imageRefineModelsDirectory.isEmpty())
					{
						job.generation.imageRefine.modelsDir =
							QDir::cleanPath(options.imageRefineModelsDirectory)
								.toUtf8()
								.toStdString();
					}
					job.generation.animations.enabled = true;
					job.generation.animations.writeLayouts = true;
					job.execution.continueOnError = true;
					job.execution.cacheMode = HighResMvp::CacheMode::REUSE;
					job.requiredCapabilities.emplace_back("png");
					if(!terrainSeam && !seedVr2)
						job.requiredCapabilities.emplace_back("realesrgan");
					if(seedVr2)
						job.requiredCapabilities.emplace_back("seedvr2");
					if(algorithm == HighResModGenerator::EAlgorithm::GFPGAN)
					{
						const QString realEsrganModelDirectory =
							realEsrganModelDirectoryForJob();
						if(!realEsrganModelDirectory.isEmpty())
						{
							job.generation.realesrgan.modelDirectory =
								QFileInfo(realEsrganModelDirectory)
									.absoluteFilePath()
									.toUtf8()
									.toStdString();
						}
						job.generation.faceRestoration.enabled = true;
						job.generation.faceRestoration.device =
							HighResMvp::FaceRestorationDevice::AUTO;
						const QString faceModelDirectory =
							gfpganModelDirectoryForJob();
						if(!faceModelDirectory.isEmpty())
						{
							job.generation.faceRestoration.modelPath =
								QDir(faceModelDirectory)
									.filePath(
										HighResGeneration::algorithmModelName(
											HighResModGenerator::EAlgorithm::GFPGAN
										)
										+ QStringLiteral(".onnx")
									)
									.toUtf8()
									.toStdString();
						}
						job.requiredCapabilities.emplace_back("gfpgan");
					}
					return jobs.emplace(algorithm, std::move(job)).first->second;
				};

				const auto resourceOrigin = [
					loader
				](
					const ResourcePath & resource
				) -> std::pair<std::string, std::string>
				{
					const auto resourceLoaders = loader->getResourcesWithName(resource);
					// Match the filesystem lookup rule: the last mounted loader wins.
					for(const ISimpleResourceLoader * resourceLoader :
						std::views::reverse(resourceLoaders))
					{
						const auto * archive = dynamic_cast<const CArchiveLoader *>(
							resourceLoader
						);
						if(archive != nullptr)
						{
							std::string entry = resource.getOriginalName();
							const auto & entries = archive->getEntries();
							const auto found = entries.find(resource);
							if(found != entries.end())
								entry = found->second.name;
							return {
								manifestSourcePath(archive->getArchivePath()),
								std::move(entry),
							};
						}
						if(const auto * zip = dynamic_cast<const CZipLoader *>(
							resourceLoader
						))
						{
							return {
								manifestSourcePath(zip->getArchivePath()),
								zip->getEntryName(resource),
							};
						}
						if(const auto path = resourceLoader->getResourceName(resource))
							return {manifestSourcePath(*path), {}};
					}
					return {};
				};
				const auto sourceLocationsFor = [
					&options,
					&resourceOrigin
				](
					const ResourcePath & resource
				)
				{
					const auto selectedSource = options.resourceSources.find(resource);
					if(selectedSource != options.resourceSources.end()
						&& !selectedSource->second.empty())
					{
						return selectedSource->second;
					}

					const auto [sourcePath, sourceEntry] = resourceOrigin(resource);
					if(sourcePath.empty())
						return std::vector<HighResGeneration::ResourceSourceLocation>{};

					QString outputDirectory;
					const auto output = options.resourceOutputModDirectories.find(
						resource
					);
					if(output != options.resourceOutputModDirectories.end())
						outputDirectory = output->second;
					return std::vector<HighResGeneration::ResourceSourceLocation>{
						{
							QString::fromStdString(sourcePath),
							QString::fromStdString(sourceEntry),
							outputDirectory,
						},
					};
				};

				std::vector<HighResMappingDefinition> mappingsToRun = mappings;
				QHash<QString, size_t> resourceOrder;
				for(size_t index = 0; index < options.selectedResources.size(); ++index)
				{
					resourceOrder.insert(
						resourceCacheKey(options.selectedResources[index]),
						index
					);
				}
				const auto mappingOrder = [
					&resourceOrder
				](const HighResMappingDefinition & mapping)
				{
					const auto order = resourceOrder.constFind(
						resourceCacheKey(mapping.target)
					);
					return order == resourceOrder.constEnd()
						? std::numeric_limits<size_t>::max()
						: order.value();
				};
				std::stable_sort(
					mappingsToRun.begin(),
					mappingsToRun.end(),
					[&mappingOrder](
						const HighResMappingDefinition & left,
						const HighResMappingDefinition & right
					)
					{
						return mappingOrder(left) < mappingOrder(right);
					}
				);
				const auto addCapability = [](
					HighResMvp::GenerationJob & job,
					const std::string & capability
				)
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

				for(size_t index = 0; index < options.selectedResources.size(); ++index)
				{
					if(cancellation->isCancelled())
					{
						cancelPreparation();
						return;
					}
					const ResourcePath & resource = options.selectedResources[index];
					const HighResMvp::ManifestInputType type =
						resource.getType() == EResType::ANIMATION
						? HighResMvp::ManifestInputType::ANIMATION
						: HighResMvp::ManifestInputType::IMAGE;
					const auto animationIt =
						options.resourceAnimations.find(resource);
					const bool animation = animationIt
						== options.resourceAnimations.end()
						? resource.getType() == EResType::ANIMATION
						: animationIt->second;
					const auto algorithmIt = options.resourceAlgorithms.find(resource);
					const HighResModGenerator::EAlgorithm algorithm =
						algorithmIt == options.resourceAlgorithms.end()
						? options.algorithm
						: algorithmIt->second;
					if(!HighResGeneration::isGeneratorCoreAlgorithm(algorithm))
					{
						failPreparation(
							tr("The new generator core does not implement %1.")
								.arg(algorithmLabel(algorithm))
						);
						return;
					}

					HighResMvp::GenerationJob & job = makeJob(algorithm);
					if(type == HighResMvp::ManifestInputType::ANIMATION)
						addCapability(job, "def");

					const auto sourceLocations = sourceLocationsFor(resource);
					if(sourceLocations.empty())
					{
						failPreparation(
							tr("Failed to resolve the source file for resource: %1")
								.arg(QString::fromStdString(resource.getName()))
						);
						return;
					}
					const bool mirroredSourceMod =
						options.resourceSources.contains(resource);
					for(size_t sourceIndex = 0;
						sourceIndex < sourceLocations.size();
						++sourceIndex)
					{
						const HighResGeneration::ResourceSourceLocation & location =
							sourceLocations[sourceIndex];
						const QString assetId = QStringLiteral("resource-%1-%2")
													.arg(index)
													.arg(sourceIndex);
						const std::string sourcePath =
							location.path.toUtf8().toStdString();
						const std::string sourceEntry =
							location.entry.toUtf8().toStdString();
						const size_t categoryIndex = ensureCategory(
							job,
							algorithm,
							categoryTargetForResource(
								resource,
								mirroredSourceMod
									? &location.outputDirectory
									: nullptr
							)
						);

						HighResMvp::ManifestInput inputDefinition;
						inputDefinition.id = assetId.toStdString();
						inputDefinition.source.path = sourcePath;
						if(!sourceEntry.empty())
							inputDefinition.source.entry = sourceEntry;
						inputDefinition.source.originPath = sourcePath;
						inputDefinition.source.originEntry = sourceEntry;
						inputDefinition.type = type;
						inputDefinition.animation = animation;
						if(const auto seedIt = options.resourceSeeds.find(resource);
							seedIt != options.resourceSeeds.end())
						{
							inputDefinition.seed = seedIt->second.seed;
							inputDefinition.frameSeeds = seedIt->second.frameSeeds;
						}
						if(const auto refineIt = options.resourceRefines.find(resource);
							refineIt != options.resourceRefines.end())
						{
							const auto toManifestRefine = [](
								const HighResGeneration::ResourceRefineConfig & src
							)
							{
								HighResMvp::ManifestRefine dst;
								dst.prompt = src.prompt.toUtf8().toStdString();
								dst.model = src.model.isEmpty()
									? std::string("flux2-klein-4b")
									: src.model.toUtf8().toStdString();
								dst.seed = src.seed;
								dst.steps = src.steps;
								dst.cfg = src.cfg;
								dst.resolution = src.resolution;
								dst.tiled = src.tiled;
								dst.tileOverlap = src.tileOverlap;
								dst.contextPadding = src.contextPadding;
								dst.feather = src.feather;
								dst.matting = src.matting;
								dst.preserveColor = src.preserveColor;
								if(!src.referenceImage.isEmpty())
									dst.referenceImage = src.referenceImage.toUtf8().toStdString();
								dst.contours.reserve(src.contours.size());
								for(const HighResGeneration::RefineContour & contour : src.contours)
								{
									if(contour.points.size() < 3)
										continue;
									HighResMvp::ManifestRefineContour manifestContour;
									manifestContour.include = contour.include;
									manifestContour.points.reserve(contour.points.size());
									for(const HighResGeneration::RefineContourPoint & point : contour.points)
									{
										manifestContour.points.push_back(
											HighResMvp::ManifestRefineContourPoint{point.x, point.y}
										);
									}
									dst.contours.push_back(std::move(manifestContour));
								}
								return dst;
							};
							if(refineIt->second.refine.has_value()
								&& !refineIt->second.refine->empty())
							{
								inputDefinition.refine =
									toManifestRefine(*refineIt->second.refine);
							}
							for(const auto & [frameNumber, frameRefine] :
								refineIt->second.frameRefines)
							{
								if(frameNumber >= 1 && !frameRefine.empty())
								{
									inputDefinition.frameRefines[frameNumber] =
										toManifestRefine(frameRefine);
								}
							}
						}
						if(const auto featherIt = options.resourceEdgeFeathers.find(resource);
							featherIt != options.resourceEdgeFeathers.end())
						{
							const auto toManifestEdgeFeather = [](
								const HighResGeneration::ResourceEdgeFeatherConfig & src
							)
							{
								HighResMvp::ManifestEdgeFeather dst;
								dst.width = std::clamp(src.width, 0.5, 32.0);
								dst.contours.reserve(src.contours.size());
								for(const HighResGeneration::RefineContour & contour : src.contours)
								{
									if(contour.points.size() < 3)
										continue;
									HighResMvp::ManifestRefineContour manifestContour;
									manifestContour.include = contour.include;
									manifestContour.points.reserve(contour.points.size());
									for(const HighResGeneration::RefineContourPoint & point : contour.points)
									{
										manifestContour.points.push_back(
											HighResMvp::ManifestRefineContourPoint{point.x, point.y}
										);
									}
									dst.contours.push_back(std::move(manifestContour));
								}
								return dst;
							};
							if(featherIt->second.edgeFeather.has_value()
								&& !featherIt->second.edgeFeather->empty())
							{
								inputDefinition.edgeFeather =
									toManifestEdgeFeather(*featherIt->second.edgeFeather);
							}
							for(const auto & [frameNumber, frameFeather] :
								featherIt->second.frameEdgeFeathers)
							{
								if(frameNumber >= 1 && !frameFeather.empty())
								{
									inputDefinition.frameEdgeFeathers[frameNumber] =
										toManifestEdgeFeather(frameFeather);
								}
							}
						}
						if(const auto procIt = options.resourceProcessings.find(resource);
							procIt != options.resourceProcessings.end())
						{
							const auto & proc = procIt->second;
							HighResMvp::ManifestQuantization q;
							if(proc.quantizationMode == QStringLiteral("fixed"))
								q.mode = HighResMvp::QuantizationMode::FIXED;
							else if(proc.quantizationMode == QStringLiteral("none"))
								q.mode = HighResMvp::QuantizationMode::NONE;
							else
								q.mode = HighResMvp::QuantizationMode::SOURCE;
							q.bits = std::clamp(proc.quantizationBits, 1, 8);
							inputDefinition.quantization = q;

							HighResMvp::ManifestDenoise d;
							d.enabled = proc.denoiseEnabled;
							d.radius = std::clamp(proc.denoiseRadius, 0, 8);
							d.spatialSigma = static_cast<float>(
								std::clamp(proc.denoiseSpatialSigma, 0.05, 50.0)
							);
							d.colorSigma = static_cast<float>(
								std::clamp(proc.denoiseColorSigma, 0.5, 255.0)
							);
							inputDefinition.denoise = d;
						}
						inputDefinition.output =
							outputPathForResource(resource, type)
								.toUtf8()
								.toStdString();
						inputDefinition.scales = options.scales;
						job.categories[categoryIndex].files.push_back(
							std::move(inputDefinition)
						);
						preparedResources.emplace(
							assetId.toStdString(),
							ResourceMetadata{
								resource,
								type,
								options.resourceUnits.contains(resource)
									? options.resourceUnits.at(resource)
									: 1,
								options.resourceWorkloads.contains(resource)
									? options.resourceWorkloads.at(resource).totalUs()
									: 0,
							}
						);
						fileAssetIdsByTarget.emplace(
							TargetInstanceKey{resource, sourceIndex},
							assetId.toStdString()
						);
					}
				}

				if(cancellation->isCancelled())
				{
					cancelPreparation();
					return;
				}
				struct MappingSourceState
				{
					size_t categoryIndex = 0;
					std::map<QString, std::string> fileIds;
				};
				std::map<
					HighResModGenerator::EAlgorithm,
					MappingSourceState
				> mappingSourceStates;
				size_t mappingSourceIndex = 0;

				for(const HighResMappingDefinition & definition : mappingsToRun)
				{
					if(cancellation->isCancelled())
					{
						cancelPreparation();
						return;
					}
					if(definition.sources.empty())
					{
						failPreparation(
							tr("Selected mapping '%1' has no source resources.")
								.arg(definition.id)
						);
						return;
					}

					const auto algorithmIt = options.resourceAlgorithms.find(
						definition.target
					);
					const HighResModGenerator::EAlgorithm algorithm =
						algorithmIt == options.resourceAlgorithms.end()
						? options.algorithm
						: algorithmIt->second;
					if(!HighResGeneration::isGeneratorCoreAlgorithm(algorithm))
					{
						failPreparation(
							tr("The new generator core does not implement %1.")
								.arg(algorithmLabel(algorithm))
						);
						return;
					}

					HighResMvp::GenerationJob & job = makeJob(algorithm);
					addCapability(job, "mapping");
					if(HighResMvp::isSpecializedMappingAlgorithm(
						definition.mapping.processing.algorithm
					))
					{
						addCapability(job, "specializedMapping");
					}
					const auto targetLocations = sourceLocationsFor(
						definition.target
					);
					if(targetLocations.empty())
					{
						failPreparation(
							tr("Failed to resolve the mapping target: %1")
								.arg(QString::fromStdString(
									definition.target.getName()
								))
						);
						return;
					}
					const bool mirroredTarget =
						options.resourceSources.contains(definition.target);

					auto stateIt = mappingSourceStates.find(algorithm);
					if(stateIt == mappingSourceStates.end())
					{
						HighResMvp::ManifestCategory category;
						category.id = "mapping-sources";
						category.algorithm = HighResMvp::CategoryAlgorithm::SKIP;
						MappingSourceState state;
						state.categoryIndex = job.categories.size();
						job.categories.push_back(std::move(category));
						stateIt = mappingSourceStates.emplace(
							algorithm,
							std::move(state)
						).first;
					}
					MappingSourceState & sourceState = stateIt->second;

					for(size_t targetIndex = 0;
						targetIndex < targetLocations.size();
						++targetIndex)
					{
						const HighResGeneration::ResourceSourceLocation & targetLocation =
							targetLocations[targetIndex];
						const size_t targetCategoryIndex = ensureCategory(
							job,
							algorithm,
							categoryTargetForResource(
								definition.target,
								mirroredTarget
									? &targetLocation.outputDirectory
									: nullptr
							)
						);

						HighResMvp::ManifestMapping mapping = definition.mapping;
						if(mirroredTarget)
						{
							mapping.id += ':'
								+ std::to_string(targetIndex);
						}
						mapping.target.category =
							job.categories[targetCategoryIndex].id;
						mapping.sources.clear();
						for(const HighResMappingSource & source : definition.sources)
						{
							if(source.type == HighResMvp::ManifestInputType::ANIMATION)
								addCapability(job, "def");
							const auto sourceLocations = !source.path.isEmpty()
								? std::vector<HighResGeneration::ResourceSourceLocation>{
									{
										source.path,
										source.entry,
										{},
									},
								}
								: sourceLocationsFor(source.resource);
							if(sourceLocations.empty())
							{
								failPreparation(
									tr("Failed to resolve the source file for resource: %1")
										.arg(QString::fromStdString(
											source.resource.getName()
										))
								);
								return;
							}

							const auto sourceLocation = std::find_if(
								sourceLocations.rbegin(),
								sourceLocations.rend(),
								[
									&targetLocation,
									mirroredTarget
								](const HighResGeneration::ResourceSourceLocation & candidate)
								{
									return !mirroredTarget
										|| candidate.outputDirectory
											== targetLocation.outputDirectory;
								}
							);
							const HighResGeneration::ResourceSourceLocation & selectedSource =
								sourceLocation == sourceLocations.rend()
									? sourceLocations.back()
									: *sourceLocation;
							std::error_code canonicalError;
							const std::filesystem::path canonicalPath =
								selectedSource.path.isEmpty()
									? std::filesystem::path()
									: std::filesystem::weakly_canonical(
										std::filesystem::path(
											selectedSource.path.toStdWString()
										),
										canonicalError
									);
							const QString sourceIdentityPath = (
								canonicalError || canonicalPath.empty()
									? QDir::cleanPath(
										QDir::fromNativeSeparators(selectedSource.path)
									)
									: QString::fromStdWString(
										canonicalPath.generic_wstring()
									)
							).toCaseFolded();
							const QString sourceKey =
								resourceCacheKey(source.resource)
								+ QChar(0x1f)
								+ sourceIdentityPath
								+ QChar(0x1f)
								+ selectedSource.entry.toCaseFolded();
							auto fileId = sourceState.fileIds.find(sourceKey);
							if(fileId == sourceState.fileIds.end())
							{
								const std::string assetId = "mapping-source-"
									+ std::to_string(mappingSourceIndex++);
								const std::string sourcePath =
									selectedSource.path.toUtf8().toStdString();
								const std::string sourceEntry =
									selectedSource.entry.toUtf8().toStdString();

								HighResMvp::ManifestInput inputDefinition;
								inputDefinition.id = assetId;
								inputDefinition.source.path = sourcePath;
								if(!sourceEntry.empty())
									inputDefinition.source.entry = sourceEntry;
								inputDefinition.source.originPath = sourcePath;
								inputDefinition.source.originEntry = sourceEntry;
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
						const std::string mappingId = mapping.id.empty()
							? mapping.target.resourceId
							: mapping.id;
						const qint64 targetUnits =
							options.resourceUnits.contains(definition.target)
								? std::max<qint64>(
									1,
									options.resourceUnits.at(definition.target)
								)
								: 1;
						const qint64 mappingFrames = mapping.scope == "frame"
							? 1
							: targetUnits;
						job.mappings.push_back(std::move(mapping));
						preparedResources.emplace(
							mappingId,
							ResourceMetadata{
								definition.target,
								definition.target.getType() == EResType::ANIMATION
									? HighResMvp::ManifestInputType::ANIMATION
									: HighResMvp::ManifestInputType::IMAGE,
								mappingFrames,
								0,
							}
						);
						mappingsByTarget[TargetInstanceKey{
							definition.target,
							targetIndex,
						}].push_back(MappingWeightEntry{mappingId, mappingFrames});
					}
				}

				if(cancellation->isCancelled())
				{
					cancelPreparation();
					return;
				}
				if(jobs.empty())
				{
					failPreparation(tr("No supported generation tasks were selected."));
					return;
				}
				// Distribute each mapped target resource's estimated weight across
				// its mappings and any unmapped frames so per-frame mappings do not
				// multiply the target's full workload.
				for(const auto & [targetKey, entries] : mappingsByTarget)
				{
					const qint64 targetWeightUs =
						options.resourceWorkloads.contains(targetKey.resource)
							? std::max<qint64>(
								0,
								options.resourceWorkloads.at(targetKey.resource)
									.totalUs()
							)
							: 0;
					const qint64 targetUnits =
						options.resourceUnits.contains(targetKey.resource)
							? std::max<qint64>(
								1,
								options.resourceUnits.at(targetKey.resource)
							)
							: 1;
					qint64 mappedFrames = 0;
					for(const MappingWeightEntry & entry : entries)
						mappedFrames += std::max<qint64>(1, entry.frames);
					const qint64 effectiveFrames =
						std::max<qint64>(targetUnits, mappedFrames);

					qint64 distributedMappingWeightUs = 0;
					qint64 cumulativeFrames = 0;
					for(const MappingWeightEntry & entry : entries)
					{
						const qint64 entryFrames =
							std::max<qint64>(1, entry.frames);
						cumulativeFrames += entryFrames;
						const qint64 cumulativeWeight = effectiveFrames > 0
							? std::llround(
								static_cast<double>(targetWeightUs)
								* static_cast<double>(cumulativeFrames)
								/ static_cast<double>(effectiveFrames)
							)
							: 0;
						const qint64 entryWeightUs = std::max<qint64>(
							0,
							cumulativeWeight - distributedMappingWeightUs
						);
						distributedMappingWeightUs += entryWeightUs;
						if(const auto it = preparedResources.find(entry.mappingId);
							it != preparedResources.end())
						{
							it->second.units = entryFrames;
							it->second.weightUs = entryWeightUs;
						}
					}

					if(const auto fileIt = fileAssetIdsByTarget.find(targetKey);
						fileIt != fileAssetIdsByTarget.end())
					{
						if(const auto resIt =
							preparedResources.find(fileIt->second);
							resIt != preparedResources.end())
						{
							const qint64 unmappedFrames =
								std::max<qint64>(0, targetUnits - mappedFrames);
							resIt->second.units = unmappedFrames;
							resIt->second.weightUs = unmappedFrames > 0
								? std::max<qint64>(
									0,
									targetWeightUs - distributedMappingWeightUs
								)
								: 0;
						}
					}
				}
				for(const auto & [assetId, metadata] : preparedResources)
				{
					(void)assetId;
					preparedResourceUnits += std::max<qint64>(0, metadata.units);
				}
				const qint64 scaleCount = std::max<qint64>(
					1,
					static_cast<qint64>(options.scales.size())
				);
				for(const auto & [algorithm, job] : jobs)
				{
					qint64 batchWeightUs = 0;
					std::unordered_map<std::string, BatchEtaAssetState> assetEta;
					const auto registerEtaAsset = [
						&preparedResources,
						&batchWeightUs,
						&assetEta,
						scaleCount
					](const std::string & assetId)
					{
						const auto it = preparedResources.find(assetId);
						if(it == preparedResources.end())
							return;
						const qint64 weightUs =
							std::max<qint64>(0, it->second.weightUs);
						if(weightUs <= 0)
							return;
						const qint64 expectedOutputs =
							std::max<qint64>(1, it->second.units) * scaleCount;
						auto & slot = assetEta[assetId];
						if(slot.weightUs == 0)
						{
							slot.weightUs = weightUs;
							slot.expectedOutputs = expectedOutputs;
						}
						else
						{
							slot.weightUs += weightUs;
							slot.expectedOutputs += expectedOutputs;
						}
						batchWeightUs += weightUs;
					};
					for(const auto & category : job.categories)
					{
						for(const auto & file : category.files)
							registerEtaAsset(file.id);
					}
					for(const auto & mapping : job.mappings)
					{
						const std::string mappingId = mapping.id.empty()
							? mapping.target.resourceId
							: mapping.id;
						registerEtaAsset(mappingId);
					}
					batchWeightsUs[algorithm] = batchWeightUs;
					batchAssetEtas[algorithm] = std::move(assetEta);
				}
				QMetaObject::invokeMethod(
					this,
					[
						this,
						preparedResources = std::move(preparedResources),
						preparedResourceUnits
					]() mutable
					{
						resourcesByAssetId = std::move(preparedResources);
						totalResourceUnits = preparedResourceUnits;
						emit resourceProgressUpdated(
							0,
							static_cast<int>(totalResourceUnits)
						);
					},
					Qt::QueuedConnection
				);
			}
			catch(const std::exception & exception)
			{
				failPreparation(exception.what());
				return;
			}
			catch(...)
			{
				failPreparation(tr("Unknown generation setup failure."));
				return;
			}

			const std::filesystem::path workerPath = std::filesystem::path(
				QFileInfo(corePath).absoluteFilePath().toStdWString()
			);
			struct PreparedGenerationRun
			{
				HighResModGenerator::EAlgorithm algorithm;
				HighResMvp::GenerationJob job;
				HighResMvp::GenerationRunOptions runOptions;
				qint64 totalWeightUs = 0;
				HighResModGenerator::Options::BatchEtaOverhead overhead;
				std::unordered_map<std::string, BatchEtaAssetState> assetEta;
			};
			std::vector<PreparedGenerationRun> runs;
			for(auto & [algorithm, job] : jobs)
			{
				const qint64 batchWeightUs = batchWeightsUs.contains(algorithm)
					? batchWeightsUs.at(algorithm)
					: 0;
				std::unordered_map<std::string, BatchEtaAssetState> assetEta;
				if(const auto etaIt = batchAssetEtas.find(algorithm);
					etaIt != batchAssetEtas.end())
				{
					assetEta = std::move(etaIt->second);
				}
				HighResMvp::GenerationRunOptions runOptions;
				runOptions.sessionLogPath = std::filesystem::path(
					QFileInfo(logPath).absoluteFilePath().toStdWString()
				);
				runOptions.sessionCsvPath = std::filesystem::path(
					QFileInfo(csvPath).absoluteFilePath().toStdWString()
				);
				if(HighResGeneration::isAiUpscalerAlgorithm(algorithm))
				{
					QString modelDirectory;
					if(algorithm == HighResModGenerator::EAlgorithm::GFPGAN)
					{
						modelDirectory = realEsrganModelDirectoryForJob();
					}
					else if(
						options.algorithmBackendPaths.contains(algorithm)
					)
					{
						modelDirectory =
							options.algorithmBackendPaths.at(algorithm);
					}
					else
					{
						modelDirectory = options.backendPath;
					}
					if(!modelDirectory.isEmpty())
					{
						runOptions.modelDirectory = std::filesystem::path(
							QFileInfo(modelDirectory)
								.absoluteFilePath()
								.toStdWString()
						);
					}
					runOptions.model =
						algorithm == HighResModGenerator::EAlgorithm::GFPGAN
						? std::wstring(L"realesrgan-x4plus")
						: HighResGeneration::algorithmModelName(algorithm)
							.toStdWString();
				}
				const auto overheadIt = options.algorithmEtaOverheads.find(algorithm);
				const HighResModGenerator::Options::BatchEtaOverhead batchOverhead =
					overheadIt != options.algorithmEtaOverheads.end()
						? overheadIt->second
						: HighResModGenerator::Options::BatchEtaOverhead{};
				runs.push_back(PreparedGenerationRun{
					algorithm,
					std::move(job),
					std::move(runOptions),
					batchWeightUs,
					batchOverhead,
					std::move(assetEta),
				});
			}

			CallbackEventSink events(
				[this](const HighResMvp::GenerationEvent & event)
				{
					QMetaObject::invokeMethod(
						this,
						[this, event]()
						{
							dispatchEvent(event);
						},
						Qt::QueuedConnection
					);
				},
				&generatedOutputs,
				[this](const std::string & assetId, bool skipped)
				{
					recordEtaEvent(assetId, skipped);
				}
			);
			std::vector<HighResMvp::GenerationRunSummary> summaries;
			for(size_t runIndex = 0; runIndex < runs.size(); ++runIndex)
			{
				auto & run = runs[runIndex];
				if(cancellation->isCancelled())
					break;
				qint64 futureEstimatedMs = 0;
				for(size_t nextIndex = runIndex + 1; nextIndex < runs.size(); ++nextIndex)
				{
					const auto & nextRun = runs[nextIndex];
					futureEstimatedMs += (nextRun.totalWeightUs + 500) / 1000
						+ std::max<qint64>(0, nextRun.overhead.startupMs)
						+ std::max<qint64>(0, nextRun.overhead.zipMs)
						+ std::max<qint64>(0, nextRun.overhead.refineMs);
				}
				beginBatchEtaTracking(
					std::move(run.assetEta),
					run.totalWeightUs,
					run.overhead,
					futureEstimatedMs
				);

				const auto packPathForCategory = [
					&run
				](const HighResMvp::ManifestCategory & category) -> QString
				{
					if(!category.pack)
						return {};
					const std::filesystem::path path =
						run.job.baseDirectory
						/ HighResMvp::pathFromUtf8(category.pack->path);
					return QFileInfo(
						QString::fromStdWString(path.wstring())
					).absoluteFilePath();
				};
				HighResMvp::GenerationRunSummary summary;
				try
				{
					bool schemeMismatch = false;
					for(const HighResMvp::ManifestCategory & category :
						run.job.categories)
					{
						if(
							!category.pack
							|| category.algorithm
								== HighResMvp::CategoryAlgorithm::SKIP
						)
						{
							continue;
						}
						const QString packPath = packPathForCategory(category);
						if(!QFileInfo::exists(packPath))
							continue;
						const auto existingScheme =
							readGeneratedSchemeForPack(packPath);
						if(
							existingScheme
							&& *existingScheme == run.algorithm
						)
						{
							continue;
						}
						// A pack records one scheme; stale outputs from another
						// model must not be merged into the new pack.
						if(!QFile::remove(packPath))
						{
							throw std::runtime_error(
								tr("Failed to replace the existing HD pack: %1")
									.arg(packPath)
									.toStdString()
							);
						}
						const QString schemePath =
							generatedSchemePathForPack(packPath);
						if(
							QFileInfo::exists(schemePath)
							&& !QFile::remove(schemePath)
						)
						{
							throw std::runtime_error(
								tr("Failed to replace the HD scheme metadata: %1")
									.arg(schemePath)
									.toStdString()
							);
						}
						schemeMismatch = true;
					}
					for(const HighResMvp::ManifestCategory & category :
						run.job.categories)
					{
						if(
							!category.pack
							|| category.algorithm == HighResMvp::CategoryAlgorithm::SKIP
						)
						{
							continue;
						}
						const QString packPath = packPathForCategory(category);
						if(!writeGeneratedSchemeForPack(packPath, run.algorithm))
						{
							const QString message = tr(
								"Failed to record the generated HD scheme: %1"
							).arg(packPath);
							logGlobal->warn("%s", message.toStdString());
							events.report(HighResMvp::GenerationEvent{
								HighResMvp::GenerationEventKind::WARNING,
								"Scheme",
								{},
								message.toStdString(),
							});
						}
					}
					run.runOptions.force = schemeMismatch;

					HighResMvp::GenerationWorkerClient client(workerPath);
					summary = client.run(
						run.job,
						run.runOptions,
						events,
						*cancellation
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
					summary.exitCode = 1;
					summary.modId = run.job.output.mod.id;
				}
				if(summary.exitCode == 0)
				{
					for(const HighResMvp::ManifestCategory & category :
						run.job.categories)
					{
						if(
							!category.pack
							|| category.algorithm == HighResMvp::CategoryAlgorithm::SKIP
						)
						{
							continue;
						}
						const QString packPath =
							packPathForCategory(category);
						if(!QFileInfo::exists(packPath))
							continue;
						if(
							!writeGeneratedSchemeForPack(
								packPath,
								run.algorithm
							)
						)
						{
							const QString message = tr(
								"Failed to record the generated HD scheme: %1"
							).arg(packPath);
							logGlobal->warn("%s", message.toStdString());
							events.report(HighResMvp::GenerationEvent{
								HighResMvp::GenerationEventKind::WARNING,
								"Scheme",
								{},
								message.toStdString(),
							});
						}
					}
				}
				HighResModGenerator::invalidateGeneratedCache(
					QString::fromStdWString(run.job.baseDirectory.wstring())
				);
				summaries.push_back(std::move(summary));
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
}

void WorkerProcessController::dispatchEvent(const HighResMvp::GenerationEvent & event)
{
	const QString message = QString::fromStdString(event.message);
	switch(event.kind)
	{
	case HighResMvp::GenerationEventKind::PROGRESS:
	{
		const bool overall = event.stage == "Run" || event.stage == "Pack";
		const bool batchCompleted =
			overall && event.total > 0 && event.completed >= event.total;
		const qint64 weightedRemainingMs = computeWeightedRemainingMs(
			event.estimatedRemainingMs,
			batchCompleted
		);
		if(overall && event.total > 0)
		{
			lastPercent = static_cast<int>(
				std::clamp<size_t>(event.completed * 100 / event.total, 0, 100)
			);
			emit progressDetailsUpdated(
				static_cast<int>(event.completed),
				static_cast<int>(event.total),
				weightedRemainingMs,
				-1.0
			);
		}
		QString status = QString::fromStdString(event.stage);
		if(!event.assetId.empty())
			status += QStringLiteral(": ") + QString::fromStdString(event.assetId);
		if(weightedRemainingMs >= 0)
		{
			const qint64 totalSeconds = (weightedRemainingMs + 500) / 1000;
			const qint64 hours = totalSeconds / 3600;
			const qint64 minutes = (totalSeconds % 3600) / 60;
			const qint64 seconds = totalSeconds % 60;
			status += tr(" | remaining %1")
						  .arg(QStringLiteral("%1:%2:%3")
								   .arg(hours, 2, 10, QLatin1Char('0'))
								   .arg(minutes, 2, 10, QLatin1Char('0'))
								   .arg(seconds, 2, 10, QLatin1Char('0')));
		}
		emit progressUpdated(lastPercent, status);
		break;
	}
	case HighResMvp::GenerationEventKind::RESOURCE_GENERATED:
	{
		markResourceProgress(event);
		const QString assetId = sourceAssetId(event.assetId);
		const auto it = resourcesByAssetId.find(assetId.toStdString());
		if(it != resourcesByAssetId.end())
		{
			emit resourceGenerated(
				QString::fromStdString(it->second.resource.getName()),
				static_cast<int>(it->second.resource.getType()),
				event.scale
			);
		}
		break;
	}
	case HighResMvp::GenerationEventKind::SKIPPED:
		markResourceProgress(event);
		break;
	case HighResMvp::GenerationEventKind::METRICS:
		if(event.cacheFileCount >= 0)
			liveCacheFileCount.store(event.cacheFileCount, std::memory_order_relaxed);
		if(event.cacheSizeBytes >= 0)
			liveCacheSizeBytes.store(event.cacheSizeBytes, std::memory_order_relaxed);
		if(event.cpuUtilizationPercent >= 0.0
			|| event.memoryUtilizationPercent >= 0.0
			|| event.gpuUtilizationPercent >= 0.0
			|| event.gpuMemoryBandwidthUtilizationPercent >= 0.0)
		{
			emit performanceUpdated(
				event.cpuUtilizationPercent,
				event.memoryUtilizationPercent,
				event.gpuUtilizationPercent,
				event.gpuMemoryBandwidthUtilizationPercent
			);
		}
		break;
	case HighResMvp::GenerationEventKind::PACK_GENERATED:
		emit resourcePackGenerated();
		break;
	case HighResMvp::GenerationEventKind::WARNING:
		emit logMessage(tr("Warning: %1").arg(message));
		break;
	case HighResMvp::GenerationEventKind::ERROR_MESSAGE:
		lastError = message;
		emit logMessage(tr("Error: %1").arg(message));
		break;
	case HighResMvp::GenerationEventKind::LOG:
		emit logMessage(message);
		break;
	}
}

void WorkerProcessController::beginBatchEtaTracking(
	std::unordered_map<std::string, BatchEtaAssetState> assetEta,
	qint64 batchWeightUs,
	const HighResModGenerator::Options::BatchEtaOverhead & batchOverhead,
	qint64 remainingBatchesEstimatedMs
)
{
	std::lock_guard<std::mutex> lock(etaMutex);
	currentBatchAssetEta = std::move(assetEta);
	currentBatchTotalWeightUs = std::max<qint64>(0, batchWeightUs);
	currentBatchCompletedGeneratedWeightUs = 0;
	currentBatchSkippedWeightUs = 0;
	currentBatchFirstGeneratedElapsedMs = -1;
	currentBatchFirstGeneratedWeightUs = 0;
	currentBatchStartupMs = std::max<qint64>(0, batchOverhead.startupMs);
	currentBatchZipMs = std::max<qint64>(0, batchOverhead.zipMs);
	currentBatchRefineMs = std::max<qint64>(0, batchOverhead.refineMs);
	futureBatchesEstimatedMs = std::max<qint64>(0, remainingBatchesEstimatedMs);
	currentBatchTimer.start();
}

void WorkerProcessController::recordEtaEvent(
	const std::string & requestId,
	bool skipped
)
{
	std::lock_guard<std::mutex> lock(etaMutex);
	if(currentBatchTotalWeightUs <= 0 || currentBatchAssetEta.empty())
		return;

	auto it = currentBatchAssetEta.find(requestId);
	if(it == currentBatchAssetEta.end())
	{
		const size_t separator = requestId.find(' ');
		if(separator != std::string::npos)
			it = currentBatchAssetEta.find(requestId.substr(0, separator));
	}
	if(it == currentBatchAssetEta.end())
		return;

	BatchEtaAssetState & state = it->second;
	if(state.weightUs <= 0)
		return;

	++state.completedOutputs;
	const qint64 targetCreditedUs = state.expectedOutputs > 0
		? std::min(
			state.weightUs,
			static_cast<qint64>(std::llround(
				static_cast<double>(state.weightUs)
				* static_cast<double>(state.completedOutputs)
				/ static_cast<double>(state.expectedOutputs)
			))
		)
		: state.weightUs;
	const qint64 delta = std::max<qint64>(0, targetCreditedUs - state.creditedUs);
	if(delta <= 0)
		return;
	state.creditedUs += delta;

	if(skipped)
	{
		currentBatchSkippedWeightUs = std::min(
			currentBatchTotalWeightUs,
			currentBatchSkippedWeightUs + delta
		);
	}
	else
	{
		if(currentBatchFirstGeneratedElapsedMs < 0 && currentBatchTimer.isValid())
		{
			currentBatchFirstGeneratedElapsedMs = currentBatchTimer.elapsed();
			currentBatchFirstGeneratedWeightUs = delta;
		}
		currentBatchCompletedGeneratedWeightUs = std::min(
			currentBatchTotalWeightUs,
			currentBatchCompletedGeneratedWeightUs + delta
		);
	}
}

qint64 WorkerProcessController::computeWeightedRemainingMs(
	const std::optional<int64_t> & fallbackMs,
	bool batchCompleted
) const
{
	std::lock_guard<std::mutex> lock(etaMutex);
	if(currentBatchTotalWeightUs <= 0)
		return fallbackMs.value_or(-1);

	const double futureMs = static_cast<double>(futureBatchesEstimatedMs);
	if(batchCompleted)
		return std::max<qint64>(0, std::llround(futureMs));

	const qint64 accountedUs = std::min(
		currentBatchTotalWeightUs,
		currentBatchCompletedGeneratedWeightUs + currentBatchSkippedWeightUs
	);
	const qint64 remainingBatchUs = std::max<qint64>(
		0,
		currentBatchTotalWeightUs - accountedUs
	);
	const double totalBatchMs = static_cast<double>(currentBatchTotalWeightUs) / 1000.0;
	const double remainingBatchMs = static_cast<double>(remainingBatchUs) / 1000.0;
	const double remainingZipMs = totalBatchMs > 0.0
		? static_cast<double>(currentBatchZipMs) * (remainingBatchMs / totalBatchMs)
		: 0.0;
	const double refineMs = static_cast<double>(currentBatchRefineMs);
	if(remainingBatchUs <= 0)
		return std::max<qint64>(0, std::llround(refineMs + futureMs));

	const double elapsedMs = currentBatchTimer.isValid()
		? static_cast<double>(currentBatchTimer.elapsed())
		: 0.0;
	if(!currentBatchTimer.isValid() || currentBatchFirstGeneratedElapsedMs < 0)
	{
		const double remainingStartupMs = std::max(
			0.0,
			static_cast<double>(currentBatchStartupMs) - elapsedMs
		);
		return std::max<qint64>(
			0,
			std::llround(remainingStartupMs + remainingBatchMs + remainingZipMs + refineMs + futureMs)
		);
	}

	// Measure throughput strictly after model startup and skip-phase completion so
	// initial Python/model load latency does not inflate speedRatio early in a batch.
	const double priorMs = std::clamp(totalBatchMs * 0.03, 30000.0, 180000.0);
	const double genElapsedMs = std::max(
		0.0,
		elapsedMs - static_cast<double>(currentBatchFirstGeneratedElapsedMs)
	);
	const double genWeightMs = std::max(
		0.0,
		static_cast<double>(
			currentBatchCompletedGeneratedWeightUs - currentBatchFirstGeneratedWeightUs
		) / 1000.0
	);
	const double speedRatio = std::clamp(
		(priorMs + genElapsedMs) / (priorMs + genWeightMs),
		0.1,
		10.0
	);
	return std::max<qint64>(
		0,
		std::llround(speedRatio * (remainingBatchMs + remainingZipMs) + refineMs + futureMs)
	);
}

void WorkerProcessController::markResourceProgress(
	const HighResMvp::GenerationEvent & event
)
{
	const std::string assetId = sourceAssetId(event.assetId).toStdString();
	const auto metadata = resourcesByAssetId.find(assetId);
	if(metadata == resourcesByAssetId.end())
		return;

	std::set<int> & completedScales = completedScalesByAssetId[assetId];
	completedScales.insert(event.scale);
	if(static_cast<int>(completedScales.size()) < std::max(1, selectedScaleCount))
		return;
	if(!completedResourceIds.insert(assetId).second)
		return;

	completedResourceUnits += std::max<qint64>(1, metadata->second.units);
	emit resourceProgressUpdated(
		static_cast<int>(completedResourceUnits),
		static_cast<int>(totalResourceUnits)
	);
}

void WorkerProcessController::finishRun(
	const std::vector<HighResMvp::GenerationRunSummary> & summaries
)
{
	running.store(false, std::memory_order_release);
	liveCacheFileCount.store(-1, std::memory_order_relaxed);
	liveCacheSizeBytes.store(-1, std::memory_order_relaxed);
	if(workerThread.joinable())
		workerThread.join();

	size_t failed = 0;
	bool cancelled = cancellationRequested.load(std::memory_order_acquire);
	bool allSucceeded = !summaries.empty();
	QStringList modIds;
	for(const HighResMvp::GenerationRunSummary & summary : summaries)
	{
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

	cancellationRequested.store(false, std::memory_order_release);
	if(cancelled)
	{
		emit generationCanceled();
	}
	else if(allSucceeded)
	{
		emit generationFinished(joinedModIds);
	}
	else
	{
		const QString failure = lastError.isEmpty()
			? tr("The high-resolution generator core reported %1 failed task(s).").arg(failed)
			: lastError;
		emit generationFailed(failure);
	}
	emit processStopped();
}

void WorkerProcessController::resetSession()
{
	cancellation.reset();
	resourcesByAssetId.clear();
	completedScalesByAssetId.clear();
	completedResourceIds.clear();
	selectedScaleCount = 0;
	completedResourceUnits = 0;
	totalResourceUnits = 0;
	liveCacheFileCount.store(0, std::memory_order_relaxed);
	liveCacheSizeBytes.store(0, std::memory_order_relaxed);
	{
		std::lock_guard<std::mutex> lock(etaMutex);
		currentBatchAssetEta.clear();
		currentBatchTotalWeightUs = 0;
		currentBatchCompletedGeneratedWeightUs = 0;
		currentBatchSkippedWeightUs = 0;
		currentBatchFirstGeneratedElapsedMs = -1;
		currentBatchFirstGeneratedWeightUs = 0;
		currentBatchStartupMs = 0;
		currentBatchZipMs = 0;
		currentBatchRefineMs = 0;
		futureBatchesEstimatedMs = 0;
		currentBatchTimer.invalidate();
	}
	generatedOutputs.store(0, std::memory_order_release);
}

QString WorkerProcessController::sourceAssetId(const std::string & requestId) const
{
	const QString value = QString::fromStdString(requestId);
	const int separator = value.indexOf(QChar(' '));
	return separator < 0 ? value : value.left(separator);
}
