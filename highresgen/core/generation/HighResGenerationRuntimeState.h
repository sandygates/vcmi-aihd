/*
 * HighResGenerationRuntimeState.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "HighResGenerationState.h"
#include "HighResGenerationTypes.h"
#include "inference/GFPGANFaceRestorer.h"
#include "inference/RealESRGANUpscaler.h"
#include "pipeline/HighResDirectTaskTypes.h"
#include "upscale/HighResUpscaleCache.h"

#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QMap>
#include <QPair>
#include <QProcess>
#include <QQueue>
#include <QSet>
#include <QString>
#include <QVector>

#include <atomic>
#include <condition_variable>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

class QTimer;

class HighResGenerationRuntimeState
{
public:
	QProcess * process = nullptr;
	QTimer * pollTimer = nullptr;
	std::vector<std::unique_ptr<RealESRGANUpscaler>> realEsrganPool;
	HighResUpscale::Cache upscaleCache;
	int realEsrganInstanceCount = 1;
	std::unique_ptr<GFPGANFaceRestorer> faceRestorer;
	std::mutex faceRestorerMutex;
	HighResGeneration::EFaceRestorationDevice faceRestorationLoadedDevice = HighResGeneration::EFaceRestorationDevice::AUTO;
	bool faceRestorationLoadedDeviceValid = false;
	HighResGeneration::Options currentOptions;
	std::vector<int> selectedScales;
	QVector<ResourcePath> resources;
	QVector<AnimationPath> animations;
	QVector<HighResGenerationState::PreparedImage> preparedImages;
	QVector<HighResGenerationState::PreparedAnimation> preparedAnimations;
	QSet<QString> preparedContentHashes;
	QSet<QString> backendHashes;
	int prepareIndex = 0;
	int animationPrepareIndex = 0;
	int finalizeIndex = 0;
	int scaleIndex = 0;
	int expectedOutputCount = 0;
	int lastProgress = 0;
	QString lastProgressStatus;
	std::atomic_bool running = false;
	std::atomic_bool cancelRequested = false;
	std::atomic_bool generationFailed = false;
	std::atomic_bool backgroundBusy = false;
	std::atomic_bool shutdownRequested = false;
	bool regenerateOutdatedOutputs = false;
	qint64 generationStartedAt = -1;
	qint64 historicalTotalMs = -1;
	qint64 expectedTotalMs = -1;
	HighResGeneration::Workload plannedTotalWorkload;
	HighResGeneration::Workload remainingWorkload;
	std::map<ResourcePath, HighResGeneration::Workload> resourceWorkloads;
	double cpuWorkCorrection = 1.0;
	double gpuWorkCorrection = 1.0;
	double ioWorkCorrection = 1.0;
	HighResGeneration::Workload currentResourcePlannedWorkload;
	HighResGeneration::Workload currentResourceActualWorkload;
	QQueue<QPair<HighResGeneration::Workload, HighResGeneration::Workload>> workloadCalibrationSamples;
	int workloadCalibrationResourcesSinceUpdate = 0;
	qint64 smoothedEtaMs = -1;
	qint64 lastEtaUpdateMs = 0;
	double lastEffectiveProgress = 0;
	QQueue<QPair<qint64, double>> recentProgress;
	QElapsedTimer overallTimer;
	QElapsedTimer backendTimer;
	QElapsedTimer preparePhaseTimer;
	QElapsedTimer finalizePhaseTimer;
	QMap<QString, HighResGenerationState::TimingStats> timingStats;
	HighResGenerationState::HardwareProfile hardwareProfile;
	QString currentRunId;
	QString activeLogPath;
	QString activeCsvPath;
	qint64 generationRowNumber = 0;
	QSet<QString> loggedAnimationDecodes;
	QSet<QString> loggedOutputs;
	QString tempRoot;
	QString inputDir;
	QString outputDir;
	QString masksDir;
	QString cacheDir;
	QString backendInputDir;
	QString finalModDir;
	QString processLog;
	int skippedOutputCount = 0;
	int failedInputCount = 0;
	int lastBackendProgressLogged = -1;
	int lastPrepareProgressLogged = -1;
	int generatedImageCount = 0;
	int skippedImageCount = 0;
	int directResourceIndex = 0;
	int directAnimationIndex = 0;
	int directCompletedSteps = 0;
	int directTotalSteps = 0;
	int calibrationSampleCount = 0;
	double calibrationGpuRatioSum = 0.0;
	double calibrationIoRatioSum = 0.0;
	double calibrationCpuRatioSum = 0.0;
	int calibrationGpuRatioCount = 0;
	int calibrationIoRatioCount = 0;
	int calibrationCpuRatioCount = 0;
	std::vector<int> animationFrameCounts;
	qint64 directX4CacheBytes = 0;
	QHash<QString, HighResDirectTask::DirectX4CacheEntry> directX4Cache;
	std::list<QString> directX4CacheOrder;
	std::mutex directX4CacheMutex;
	QHash<QString, std::shared_ptr<HighResDirectTask::DirectX4Flight>> directX4Flights;
	std::condition_variable directX4FlightsCondition;
	std::mutex directX4FlightsMutex;
	QSet<QString> nonCacheableContentHashes;
	QImage interfaceKeyingBackground;
	QHash<QString, HighResGenerationState::InterfaceKeyingPlacement> interfaceKeyingPlacements;
	int generationThreadCount = 1;
	std::atomic<qint64> deduplicatedX4Count = 0;
	std::atomic<qint64> nonCacheableHashCount = 0;
	double overallSpeedup = -1.0;
	int sampledWorkloadCount = 0;
	bool overallSpeedupMeasured = false;
	bool multithreadingPrepared = false;
	int generatedModFaceRestoration = 0;
	bool faceRestorationManifestFinalized = false;
	QString activeGenerationPhase;
};
