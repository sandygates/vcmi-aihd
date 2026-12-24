/*
 * HighResGenerationController.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "../../core/generation/HighResModGenerator.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QObject>
#include <QString>

#include <map>
#include <vector>

class QThread;
class WorkerProcessController;

/// Owns the generator thread, generator instance, worker process, and generation state.
class HighResGenerationController final : public QObject
{
public:
	/// State shared by generation, diagnostics, and progress presentation.
	struct State
	{
		bool benchmarkRunning = false;
		bool benchmarkSucceeded = false;
		bool benchmarkFailed = false;
		QString lastEstimateLogKey;
		qint64 lastLogSize = -1;
		qint64 lastCsvSize = -1;
		int diagnosticAlgorithm = -1;
		QString workerExecutablePath;
		QString sessionLogPath;
		QString sessionCsvPath;
		qint64 currentEstimateBytes = 0;
		qint64 currentEstimateMs = 0;
		qint64 currentTaskCount = 0;
		qint64 currentResourceUnitCount = 0;
		int activeMappingCount = 0;
		int currentResourceCompleted = 0;
		int currentResourceTotal = 0;
		HighResModGenerator::Workload currentTotalWorkload;
		std::map<ResourcePath, HighResModGenerator::Workload> currentResourceWorkloads;
		std::map<ResourcePath, qint64> currentResourceUnits;
		std::map<HighResModGenerator::EAlgorithm, HighResModGenerator::Options::BatchEtaOverhead> currentAlgorithmEtaOverheads;
		qint64 frozenEstimateBytes = 0;
		qint64 frozenEstimateMs = 0;
		qint64 lastRunDurationMs = -1;
		qint64 lastRunSizeBytes = -1;
		int currentCompleted = 0;
		int currentTotal = 0;
		double currentAcceleration = -1.0;
		QDateTime runStartedAt;
		QElapsedTimer runElapsedTimer;
		QDateTime expectedFinishAt;
		bool showLastRunSummary = false;
		QString realEsrganModelDirectory;
		std::vector<HighResModGenerator::EAlgorithm> activeAlgorithms;
	};

	explicit HighResGenerationController(QObject * parent = nullptr);
	~HighResGenerationController() override;

	/// Starts the generator session on the generator thread.
	void beginUiSession(const QString & logPath);
	/// Detaches the generator thread and releases the application when it stops.
	void shutdown(QObject * owner, bool requestGeneratorShutdown);

	QThread * thread;
	HighResModGenerator * generator;
	WorkerProcessController * workerProcess;
	State state;

private:
	bool shutdownRequested = false;
};
