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

#include "Global.h"

#include "lib/filesystem/ResourcePath.h"
#include "HighResGenerationTypes.h"
#include "inference/RealESRGANUpscaler.h"

#include <QByteArray>
#include <QImage>
#include <QObject>
#include <QSize>
#include <QString>
#include <QVector>

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

class ISimpleResourceLoader;

class HighResModGenerator : public QObject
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

	struct GeneratedFrameLookup
	{
		bool found = false;
		int scale = 0;
		std::vector<int> availableScales;
		QString filePath;
		qint64 updatedAtMs = 0;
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

	bool isBusy() const;
	void beginSession(const QString & logPath, const QString & csvPath = {});
	void logSessionInfo(const QString & message);
	void requestShutdown();
	void benchmark(const QString & modelDirectory);

signals:
	void benchmarkFinished(double gpuSpeed, double ioSpeed, double cpuSpeed, bool cpuFallback, const QString & backendName);
	void benchmarkFailed(const QString & message);

private:
	void appendGenerationTextLog(const QString & line);
	bool ensureInferencePool(int count, const QString & modelDirectory, QString & error);

	static QString scaledResourcePath(const ResourcePath & resource, int scale);
	static QString animationBaseName(const AnimationPath & resource);
	static QString animationFrameFileName(size_t group, size_t frame);
	static QString scaledAnimationDirectory(const AnimationPath & resource, int scale);
	static bool largerAnimationSource(const ResourcePath & resource, ResourcePath & source);
	static bool decodeImage(const QByteArray & data, QImage & image);
	static bool decodeResourceFramesData(
		const QByteArray & data,
		const ResourcePath & resource,
		qint64 byteSize,
		std::map<size_t, std::vector<QImage>> & frames,
		ResourceInfo & info
	);

	QString activeLogPath;
	std::vector<std::unique_ptr<RealESRGANUpscaler>> realEsrganPool;
	std::atomic_bool cancelRequested{false};
	std::atomic_bool backgroundBusy{false};

	static std::atomic<double> gpuTimeScale;
	static std::atomic<double> ioTimeScale;
	static std::atomic<double> cpuTimeScale;
};
