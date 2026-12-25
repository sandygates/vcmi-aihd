/*
 * HighResModGenerator.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "../../../Global.h"

#include "../../../lib/filesystem/ResourcePath.h"
#include "HighResGenerationRuntimeState.h"
#include "HighResGenerationState.h"
#include "HighResGenerationTypes.h"
#include "inference/GFPGANFaceRestorer.h"
#include "inference/RealESRGANUpscaler.h"
#include "pipeline/HighResDirectTaskTypes.h"
#include "pipeline/HighResDirectTypes.h"

#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QJsonObject>
#include <QMap>
#include <QPair>
#include <QPoint>
#include <QProcess>
#include <QQueue>
#include <QRect>
#include <QSet>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVector>

#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <functional>

class ISimpleResourceLoader;
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

class HighResModGenerator : public QObject, private HighResGenerationRuntimeState
{
	Q_OBJECT

public:
	using EAlgorithm = HighResGeneration::EAlgorithm;
	using EDuplicateDiffLevel = HighResGeneration::EDuplicateDiffLevel;
	using EFaceRestorationDevice = HighResGeneration::EFaceRestorationDevice;
	using EResourceCategory = HighResGeneration::EResourceCategory;
	using Workload = HighResGeneration::Workload;
	using Options = HighResGeneration::Options;
	using ResourceInfo = HighResGeneration::ResourceInfo;
	using ResourceFrameReference = HighResGeneration::ResourceFrameReference;
	using ResourceGenerationStatusQuery = HighResGeneration::ResourceGenerationStatusQuery;
	using ResourceGenerationStatus = HighResGeneration::ResourceGenerationStatus;
	using GeneratedResourceInfo = HighResGeneration::GeneratedResourceInfo;
	using ForegroundCutoutSource = HighResGeneration::ForegroundCutoutSource;
	using GenerationEstimate = HighResGeneration::GenerationEstimate;
	using EstimateContext = HighResGeneration::EstimateContext;
	using AnimationMappingReview = HighResGeneration::AnimationMappingReview;

	struct GeneratedResourceRemovalRequest
	{
		ResourcePath resource;
		EAlgorithm algorithm;
	};

	struct GeneratedResourceRemovalResult
	{
		int requestedResources = 0;
		int removedResources = 0;
		int rewrittenArchives = 0;
		int deletedArchives = 0;
		qint64 elapsedMs = 0;
	};

	static constexpr auto supportedScales = HighResGeneration::supportedScales;

	explicit HighResModGenerator(QObject * parent = nullptr);

	static QString modId(EAlgorithm algorithm);
	static QString generatedModPath(EAlgorithm algorithm);
	static bool isGeneratedModCurrent(EAlgorithm algorithm);
	static void invalidateGeneratedCache(const QString & outputModPath);
	static QString faceRestorationDeviceName(EFaceRestorationDevice device);
	static EResourceCategory categoryForResource(const ResourcePath & resource);
	static EResourceCategory semanticCategoryForResource(const ResourcePath & resource);
	static QString categoryKey(EResourceCategory category);
	static std::map<EResourceCategory, int> categoryCounts();
	static std::map<EResourceCategory, std::vector<ResourcePath>> categorizedResources(
		const std::function<void(int, int)> & progress = {},
		const ISimpleResourceLoader * loader = nullptr
	);
	static std::vector<ResourcePath> resourcesForCategories(const std::set<EResourceCategory> & categories);
	/// Resources whose generated pixels depend on a larger source or foreground composition policy.
	static std::vector<ResourcePath> cutoutAffectedResources();
	static std::vector<ForegroundCutoutSource> foregroundCutoutSources();
	static bool inspectResource(
		const ResourcePath & resource,
		ResourceInfo & info,
		const ISimpleResourceLoader * loader = nullptr
	);
	static EDuplicateDiffLevel compareResourceCopyBytes(
		const ResourcePath & resource,
		const QByteArray & candidateData,
		const QByteArray & effectiveData
	);
	static EDuplicateDiffLevel compareResourceCopies(
		const ResourcePath & resource,
		const ISimpleResourceLoader * candidateLoader,
		const ISimpleResourceLoader * effectiveLoader
	);
	static bool resourceFrameReferences(
		const ResourcePath & resource,
		std::vector<ResourceFrameReference> & frames
	);
	static bool isExternalFrameAnimationStub(const ResourcePath & resource);
	static bool isTerrainResource(const ResourcePath & resource);
	static bool loadResourcePreview(const ResourcePath & resource, QVector<QImage> & frames, ResourceInfo & info);
	static bool loadResourcePreviewSnapshot(
		const ResourcePath & resource,
		QByteArray & sourceData,
		ResourceInfo & info,
		std::vector<ResourceFrameReference> & references,
		QImage & firstFrame,
		const ISimpleResourceLoader * loader = nullptr
	);
	static bool decodeResourceFrame(
		const QByteArray & sourceData,
		const ResourceFrameReference & reference,
		QImage & frame
	);
	static bool loadResourceFrame(
		const ResourcePath & resource,
		std::optional<size_t> groupIndex,
		std::optional<size_t> frameIndex,
		QImage & frame,
		ResourceInfo & info
	);
	static bool resourceFrameSize(
		const ResourcePath & resource,
		std::optional<size_t> groupIndex,
		std::optional<size_t> frameIndex,
		QSize & size
	);
	static bool loadResourceFrames(
		const ResourcePath & resource,
		std::map<size_t, std::vector<QImage>> & frames,
		ResourceInfo & info
	);
	static bool loadResourceFramesFromFile(
		const QString & path,
		const ResourcePath & resource,
		std::map<size_t, std::vector<QImage>> & frames,
		ResourceInfo & info
	);
	struct GeneratedFrameLookup
	{
		bool found = false;
		int scale = 0;
		std::vector<int> availableScales;
		QString filePath;
		qint64 updatedAtMs = 0;
	};

	static GeneratedResourceInfo generatedResourceInfo(
		const ResourcePath & resource,
		EAlgorithm algorithm,
		const std::vector<int> & scales,
		bool ignoreGenerationVersion = false,
		const QString & outputModPath = {}
	);
	static GeneratedFrameLookup findGeneratedResourceFrame(
		const QString & outputModPath,
		const QString & entryName,
		int group,
		int frame,
		int preferredScale = 0,
		bool extractFile = true
	);
	static bool isResourceGenerated(
		const ResourcePath & resource,
		EAlgorithm algorithm,
		const std::vector<int> & scales,
		const QString & outputModPath = {}
	);
	static std::map<ResourcePath, ResourceGenerationStatus> generatedResourceStatuses(
		const std::vector<ResourceGenerationStatusQuery> & queries,
		const std::vector<int> & scales
	);
	static std::map<ResourcePath, quint8> generatedResourceScaleMasks(
		const std::vector<ResourceGenerationStatusQuery> & queries,
		const std::vector<int> & scales
	);
	static bool isResourceGeneratedInSubmod(
		const ResourcePath & resource,
		EAlgorithm algorithm,
		const std::vector<int> & scales,
		const QString & outputModPath,
		const QString & outputDirectory
	);
	static bool removeGeneratedResource(
		const ResourcePath & resource,
		EAlgorithm algorithm,
		const std::vector<int> & scales,
		const QString & outputModPath = {}
	);
	static GeneratedResourceRemovalResult removeGeneratedResources(
		const std::vector<GeneratedResourceRemovalRequest> & requests,
		const std::vector<int> & scales,
		const std::function<void(const QString &)> & log = {},
		const QString & outputModPath = {}
	);
	static GenerationEstimate estimateResources(
		const std::vector<ResourcePath> & resources,
		EAlgorithm algorithm,
		const std::vector<int> & scales,
		const QString & csvPath,
		bool multithreaded = false,
		const ISimpleResourceLoader * loader = nullptr,
		const EstimateContext & context = {}
	);
	static bool buildAnimationMappingReview(
		AnimationMappingReview & review,
		QString & error,
		const std::function<void(int, int)> & progress = {}
	);

	bool isRunning() const;
	bool isBusy() const;
	void beginSession(const QString & logPath, const QString & csvPath);
	void logSessionInfo(const QString & message);
	void start(const Options & options);
	void cancel();
	void requestShutdown();
	void benchmark(const QString & modelDirectory);
	void prepareMultithreading(const QString & modelDirectory);

signals:
	void progress(int percent, const QString & status);
	void progressDetails(int completed, int total, qint64 remainingMs, double acceleration);
	void resourceGenerated(const QString & resourceName, int resourceType, int scale);
	void benchmarkFinished(double gpuSpeed, double ioSpeed, double cpuSpeed, bool cpuFallback, const QString & backendName);
	void benchmarkFailed(const QString & message);
	void multithreadingPreparationChanged(bool ready, const QString & error);
	void calibrationUpdated(double gpuSpeed, double ioSpeed, double cpuSpeed);
	void modInstalled(const QString & modId);
	void failed(const QString & message);
	void canceled();

private:
	using PreparedImage = HighResGenerationState::PreparedImage;
	using InterfaceKeyingPlacement = HighResGenerationState::InterfaceKeyingPlacement;
	using PreparedAnimation = HighResGenerationState::PreparedAnimation;
	using TimingStats = HighResGenerationState::TimingStats;
	using HardwareProfile = HighResGenerationState::HardwareProfile;
	using FinalizeScaleResult = HighResGenerationState::FinalizeScaleResult;
	using FinalizeResult = HighResGenerationState::FinalizeResult;
	using AnimationLayoutResult = HighResGenerationState::AnimationLayoutResult;
	using DirectProcessResult = HighResDirectTask::DirectProcessResult;
	using DirectCompletedTask = HighResDirectTask::DirectCompletedTask;
	using DirectTask = HighResDirectTask::DirectTask;
	using DirectPreparedStage = HighResDirectTask::DirectPreparedStage;
	using DirectUpscaledStage = HighResDirectTask::DirectUpscaledStage;
	using DirectPostprocessGroup = HighResDirectTask::DirectPostprocessGroup;
	using DirectX4Flight = HighResDirectTask::DirectX4Flight;
	using DirectX4CacheEntry = HighResDirectTask::DirectX4CacheEntry;
	using DirectPostprocessBase = HighResDirectTask::DirectPostprocessBase;
	using DirectScaleTask = HighResDirectTask::DirectScaleTask;

	void prepareNext();
	void prepareAnimationNext();
	void loadInterfaceKeyingReferences();
	void loadNonCacheableContentHashes();
	QImage interfaceBackgroundReference(const PreparedImage & prepared, const QImage & source) const;
	void prepareMenuBackgroundContext(PreparedImage & prepared, QImage & source) const;
	bool applyHeroInfoSkillIconsHighResolution(QImage & image, const PreparedImage & prepared, int scale) const;
	QImage cropPreparedContext(const PreparedImage & prepared, const QImage & image) const;
	bool addPreparedImage(QImage image, PreparedImage prepared);
	bool isHeroPortrait(EResourceCategory category) const;
	bool ensureFaceRestorerLoaded(QString & error);
	void startPreparedGeneration();
	void prepareBackendQueue();
	void cacheBackendOutputs();
	void startBackend();
	void pollBackendOutput();
	void backendFinished(int exitCode, QProcess::ExitStatus exitStatus);
	void finalizeNext();
	FinalizeResult finalizePreparedImage(const PreparedImage & prepared) const;
	bool writeAnimationLayoutFile(const PreparedAnimation & animation, int scale, AnimationLayoutResult & result) const;
	bool writeAnimationLayouts(int scale);
	void finishGenerationSuccess();
	void finishWithError(const QString & message);
	void finishCanceled();
	void calibrateTimeScales(
		bool animation,
		qint64 pixels,
		int scale,
		qint64 sourceReadNs,
		qint64 decodeNs,
		qint64 backendNs,
		qint64 maskNs,
		qint64 encodeNs,
		qint64 commitNs
	);
	void cleanupTemporaryFiles();
	void emitProgress(int percent, const QString & status, double effectivePercent = -1);
	qint64 updateRemainingEstimate(double effectivePercent);
	QString statusWithSpeedup(const QString & status) const;
	void updateHistoricalProjection();
	qint64 estimatePhaseMs(int scale, qint64 TimingStats::*phase) const;
	void refreshHardwareProfile();
	void updateBackendGpu();
	void logHardwareProfile(const QString & phase);
	void loadTimingStats();
	void saveTimingStats() const;
	void recordTimingStats();
	void loadGenerationLog();
	void appendGenerationLog(const QStringList & fields);
	void appendGenerationTextLog(const QString & line);
	void beginLoggedOperation(const QString & operation);
	void endLoggedOperation(const QString & operation, qint64 durationMs, const QString & status = {});
	void logGenerationSummary(const QString & status);
	void logReusedOutput(const PreparedImage & prepared, int scale, const QString & relativePath);
	void logAnimationDecodeOnce(const PreparedAnimation & animation);
	void logAnimationDecode(const PreparedAnimation & animation);
	void logX4Result(const PreparedImage & prepared, const FinalizeScaleResult * x4Output);
	void logScaleResult(const PreparedImage & prepared, const FinalizeScaleResult & result);
	void logAnimationLayout(
		const PreparedAnimation & animation,
		int scale,
		const QString & relativePath,
		qint64 encodeNs,
		qint64 commitNs,
		bool reused
	);

	QString findPythonExecutable() const;
	static QString backendResultFileName(const QString & contentHash);
	static QString scaledResourcePath(const ResourcePath & resource, int scale);
	static QString animationBaseName(const AnimationPath & resource);
	static QString animationFrameFileName(size_t group, size_t frame);
	static QString scaledAnimationDirectory(const AnimationPath & resource, int scale);
	int backendScale() const;
	int currentScale() const;
	int backendProgressStart() const;
	int backendProgressEnd() const;
	int finalizeProgressStart() const;
	int finalizeProgressEnd() const;
	QString cacheModelDirectory(int resultScale) const;
	QString cacheResultPath(const QString & contentHash, int resultScale) const;
	QString resultPathForScale(const PreparedImage & prepared, int resultScale) const;
	bool isCachedResultValid(const QString & contentHash, int resultScale, const QSize & sourceSize);
	bool needsBackendInput(const QString & contentHash, const QSize & sourceSize);
	static bool largerAnimationSource(const ResourcePath & resource, ResourcePath & source);
	static QSize outputSizeFor(const PreparedImage & prepared);

	static bool decodeImage(const QByteArray & data, QImage & image);
	static bool decodeResourceFramesData(
		const QByteArray & data,
		const ResourcePath & resource,
		qint64 byteSize,
		std::map<size_t, std::vector<QImage>> & frames,
		ResourceInfo & info
	);
	bool imageHasTransparency(const QImage & image) const;
	bool prepareImageForUpscaling(
		const QImage & image,
		const QImage & backgroundReference,
		QImage & preparedImage,
		QImage & maskImage,
		bool & hasMask,
		QString & contentHash
	) const;
	bool resizeSmooth(QImage & image, const QSize & targetSize) const;
	void applySourceMask(
		const QString & sourceMaskPath,
		const QSize & contentSize,
		QImage & image
	) const;
	bool writeModJson() const;
	QString relativeOutputPath(const PreparedImage & prepared, int scale) const;
	QString absoluteOutputPath(const PreparedImage & prepared, int scale) const;
	bool isOutputComplete(const PreparedImage & prepared, int scale) const;
	bool areAllOutputsComplete(const PreparedImage & prepared) const;
	bool writeImageAtomic(
		const QString & path,
		const QImage & image,
		int quantizationBits,
		qint64 & encodeNs,
		qint64 & commitNs
	) const;
	void startDirectGeneration();
	void runDirectGeneration();
	bool prepareDirectForegroundFrames(HighResDirect::ForegroundFrames & frames, QString & error);
	HighResDirect::AnimationPreparationResult prepareDirectAnimation(
		const AnimationPath & resource,
		HighResDirect::AnimationData & data,
		QString & error
	);
	int directPipelineCapacity() const;
	DirectPreparedStage prepareDirectImageData(
		const QImage & source,
		PreparedImage prepared,
		qint64 sourceReadNs,
		qint64 sourceDecodeNs,
		bool preUpscaled
	);
	DirectUpscaledStage upscaleDirectImageData(DirectPreparedStage prepared, RealESRGANUpscaler & upscaler);
	DirectPostprocessBase prepareDirectPostprocessBase(DirectUpscaledStage upscaled);
	FinalizeScaleResult finalizeDirectScale(const DirectScaleTask & task) const;
	DirectProcessResult completeDirectResourceGroup(DirectPostprocessGroup & group) const;
	void processDirectScaleTask(
		DirectScaleTask task,
		const std::function<void(DirectCompletedTask)> & publishCompleted
	);
	void commitDirectProcessResult(const Workload & plannedWorkload, DirectProcessResult result);
	bool ensureInferencePool(int count, const QString & modelDirectory, QString & error);
	void subtractWorkload(const Workload & workload);
	void recordActualWorkload(const Workload & planned, const Workload & actual);
	void completeWorkloadResource();
	void applyWorkloadCorrections();
	QImage prepareSourceMaskForOutput(
		const QImage & sourceMask,
		const QSize & contentSize,
		const QSize & targetSize
	) const;
	void applySourceMaskImage(
		const QImage & sourceMask,
		const QSize & contentSize,
		QImage & image
	) const;

	static std::atomic<double> gpuTimeScale;
	static std::atomic<double> ioTimeScale;
	static std::atomic<double> cpuTimeScale;
};
