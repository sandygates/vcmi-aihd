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

#include <QObject>
#include <QString>

#include <atomic>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

class QTemporaryDir;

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
	bool isRunning() const;
	/// Builds a manifest job and starts the new core. Returns false on local setup failure.
	bool start(
		const HighResModGenerator::Options & options,
		const QString & outputDirectory,
		const QString & logPath,
		const QString & csvPath,
		QString & error
	);
	void cancel();

signals:
	void progressUpdated(int percent, const QString & status);
	void progressDetailsUpdated(int completed, int total, qint64 remainingMs, double acceleration);
	void resourceGenerated(const QString & resourceName, int resourceType, int scale);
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
	};

	void dispatchEvent(const HighResMvp::GenerationEvent & event);
	void finishRun(const std::vector<HighResMvp::GenerationRunSummary> & summaries);
	void appendLog(const QString & message);
	void resetSession();
	QString sourceAssetId(const std::string & requestId) const;

	QString executable;
	QString sessionLogPath;
	QString lastError;
	std::unique_ptr<QTemporaryDir> inputDirectory;
	std::shared_ptr<HighResPipeline::CancellationToken> cancellation;
	std::map<std::string, ResourceMetadata> resourcesByAssetId;
	std::vector<HighResUi::HighResMappingDefinition> selectedMappings;
	std::thread workerThread;
	std::atomic_bool running = false;
	std::atomic_bool cancellationRequested = false;
	int lastPercent = 0;
};
