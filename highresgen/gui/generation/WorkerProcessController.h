/*
 * WorkerProcessController.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "../../core/generation/HighResModGenerator.h"
#include "../mappings/HighResMappingModel.h"
#include "../../realesrgan_mvp/src/ManifestRunner.h"

#include <QElapsedTimer>
#include <QObject>
#include <QString>

#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

/// Runs highres_realesrgan_core over the control pipe and exposes Qt signals.
class WorkerProcessController final : public QObject
{
	Q_OBJECT

public:
	explicit WorkerProcessController(QObject * parent = nullptr);
	~WorkerProcessController() override;

	static QString discoverExecutable();

	QString executablePath() const;
	void setExecutablePath(const QString & path);
	void setMappings(std::vector<HighResUi::HighResMappingDefinition> mappings);
	static bool repairGeneratedModStructure(
		const QString & outputDirectory,
		const std::set<QString> & sourceModOutputDirectories,
		QString & error
	);
	bool isRunning() const;
	qint64 generatedOutputCount() const;
	qint64 cacheFileCount() const;
	qint64 cacheSizeBytes() const;
	/// Builds a manifest job and starts the new core. Returns false on local setup failure.
	bool start(
		const HighResModGenerator::Options & options,
		const QString & outputDirectory,
		const QString & outputModId,
		const QString & logPath,
		const QString & csvPath,
		QString & error
	);
	void cancel();

signals:
	void progressUpdated(int percent, const QString & status);
	void progressDetailsUpdated(int completed, int total, qint64 remainingMs, double acceleration);
	void resourceProgressUpdated(int completed, int total);
	void performanceUpdated(
		double cpuPercent,
		double memoryPercent,
		double gpuPercent,
		double vramBandwidthPercent
	);
	void resourceGenerated(const QString & resourceName, int resourceType, int scale);
	void resourcePackGenerated();
	void logMessage(const QString & message);
	void generationFinished(const QString & modId);
	void generationFailed(const QString & message);
	void generationCanceled();
	void processStopped();

private:
	struct ResourceMetadata
	{
		ResourcePath resource;
		HighResMvp::ManifestInputType type = HighResMvp::ManifestInputType::AUTO;
		qint64 units = 1;
		qint64 weightUs = 0;
	};

	struct BatchEtaAssetState
	{
		qint64 weightUs = 0;
		qint64 expectedOutputs = 1;
		qint64 completedOutputs = 0;
		qint64 creditedUs = 0;
	};

	void dispatchEvent(const HighResMvp::GenerationEvent & event);
	void markResourceProgress(const HighResMvp::GenerationEvent & event);
	void beginBatchEtaTracking(
		std::unordered_map<std::string, BatchEtaAssetState> assetEta,
		qint64 batchWeightUs,
		const HighResModGenerator::Options::BatchEtaOverhead & batchOverhead,
		qint64 remainingBatchesEstimatedMs
	);
	void recordEtaEvent(const std::string & requestId, bool skipped);
	qint64 computeWeightedRemainingMs(
		const std::optional<int64_t> & fallbackMs,
		bool batchCompleted = false
	) const;
	void finishRun(const std::vector<HighResMvp::GenerationRunSummary> & summaries);
	void resetSession();
	QString sourceAssetId(const std::string & requestId) const;

	QString executable;
	QString lastError;
	std::shared_ptr<HighResPipeline::CancellationToken> cancellation;
	std::map<std::string, ResourceMetadata> resourcesByAssetId;
	std::map<std::string, std::set<int>> completedScalesByAssetId;
	std::vector<HighResUi::HighResMappingDefinition> selectedMappings;
	std::thread workerThread;
	std::atomic_bool running = false;
	std::atomic_bool cancellationRequested = false;
	std::atomic<qint64> generatedOutputs{0};
	std::atomic<qint64> liveCacheFileCount{-1};
	std::atomic<qint64> liveCacheSizeBytes{-1};
	int lastPercent = 0;
	int selectedScaleCount = 0;
	qint64 completedResourceUnits = 0;
	qint64 totalResourceUnits = 0;
	mutable std::mutex etaMutex;
	std::unordered_map<std::string, BatchEtaAssetState> currentBatchAssetEta;
	qint64 currentBatchTotalWeightUs = 0;
	qint64 currentBatchCompletedGeneratedWeightUs = 0;
	qint64 currentBatchSkippedWeightUs = 0;
	qint64 currentBatchFirstGeneratedElapsedMs = -1;
	qint64 currentBatchFirstGeneratedWeightUs = 0;
	qint64 currentBatchStartupMs = 0;
	qint64 currentBatchZipMs = 0;
	qint64 currentBatchRefineMs = 0;
	qint64 futureBatchesEstimatedMs = 0;
	QElapsedTimer currentBatchTimer;
	std::set<std::string> completedResourceIds;
};
