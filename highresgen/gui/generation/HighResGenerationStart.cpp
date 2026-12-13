/*
 * HighResGenerationStart.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "../common/HighResDialogHelpers.h"
#include "../dialog/HighResModDialog.h"
#include "../mappings/HighResMappingModel.h"
#include "../widgets/HighResWidgets.h"
#include "WorkerProcessController.h"

#include "../../core/editors/animation-mapping/AnimationMappingEditorServer.h"

using namespace HighResUi;

namespace
{
qint64 directorySizeBytes(const QDir & directory)
{
	qint64 result = 0;
	QDirIterator iterator(
		directory.absolutePath(),
		QDir::Files | QDir::NoSymLinks,
		QDirIterator::Subdirectories
	);
	while(iterator.hasNext())
	{
		iterator.next();
		result += iterator.fileInfo().size();
	}
	return result;
}
}

HighResModGenerator::EAlgorithm HighResModDialog::selectedAlgorithm() const
{
	const auto algorithms = selectedResourceAlgorithms();
	if(algorithms.empty())
		return HighResModGenerator::EAlgorithm::REALESRGAN;

	const auto first = algorithms.begin()->second;
	if(std::all_of(
		   algorithms.begin(),
		   algorithms.end(),
		   [first](const auto & item)
		   {
			   return item.second == first;
		   }
	   ))
	{
		return first;
	}

	// Mixed selections use the Real-ESRGAN mod as their temporary staging root;
	// each resource is still generated into its own algorithm's output mod.
	return HighResModGenerator::EAlgorithm::REALESRGAN;
}


std::map<ResourcePath, HighResModGenerator::EAlgorithm>
HighResModDialog::selectedResourceAlgorithms() const
{
	return resourceModel->selectedResourceAlgorithms();
}


std::vector<int> HighResModDialog::selectedScales() const
{
	std::vector<int> result;
	if(scale2CheckBox->isChecked())
		result.push_back(2);
	if(scale3CheckBox->isChecked())
		result.push_back(3);
	if(scale4CheckBox->isChecked())
		result.push_back(4);
	return result;
}


QString HighResModDialog::defaultRealEsrganModelDirectory() const
{
	const QDir applicationDir(QCoreApplication::applicationDirPath());
	const QString modelDirectory = applicationDir.filePath("highres/realesrgan/models");
	if(QFileInfo(modelDirectory + "/realesrgan-x4plus.param").isFile()
		&& QFileInfo(modelDirectory + "/realesrgan-x4plus.bin").isFile())
	{
		return QDir::cleanPath(modelDirectory);
	}
	return {};
}


void HighResModDialog::chooseWorkerExecutable()
{
	const QString selected = QFileDialog::getOpenFileName(
		this,
		tr("Select high-resolution generator core"),
		generationController->state.workerExecutablePath,
		tr("Executable files (*.exe);;All files (*)")
	);
	if(selected.isEmpty())
		return;

	generationController->workerProcess->setExecutablePath(selected);
	generationController->state.workerExecutablePath = generationController->workerProcess->executablePath();
	workerPathButton->setToolTip(tr("Generator core executable: %1").arg(generationController->state.workerExecutablePath));
	updateStartButtonState();
}


bool HighResModDialog::checkAvailableDiskSpace(qint64 estimatedBytes)
{
	const QString targetPath = generatedModPathForSelection(selectedAlgorithm());
	QString storagePath = targetPath;
	while(!QFileInfo::exists(storagePath))
	{
		const QString parentPath = QFileInfo(storagePath).absolutePath();
		if(parentPath == storagePath)
			break;
		storagePath = parentPath;
	}

	const QStorageInfo storage(storagePath);
	if(!storage.isValid() || !storage.isReady())
	{
		logGlobal->warn("HD mod generation: unable to query free disk space for %s", storagePath.toStdString());
		return true;
	}

	const qint64 reserve = std::max<qint64>(256ll * 1024 * 1024, estimatedBytes / 10);
	const qint64 requiredBytes = std::max<qint64>(0, estimatedBytes) + reserve;
	const qint64 availableBytes = storage.bytesAvailable();
	if(availableBytes < requiredBytes)
	{
		QMessageBox::critical(
			this,
			tr("Insufficient disk space"),
			tr("The generated mod needs about %1 including working space, but only %2 is available on %3.")
				.arg(formatEstimatedSize(requiredBytes))
				.arg(formatEstimatedSize(availableBytes))
				.arg(storage.displayName())
		);
		return false;
	}

	logGlobal->info(
		"HD mod generation: disk check passed for %s; required=%lld available=%lld",
		storagePath.toStdString(),
		static_cast<long long>(requiredBytes),
		static_cast<long long>(availableBytes)
	);
	return true;
}


void HighResModDialog::scalesChanged()
{
	scheduleEstimate();
	refreshGenerationStatus();
}


void HighResModDialog::startGeneration()
{
	startGenerationInternal(true);
}

void HighResModDialog::startGenerationInternal(bool confirmExistingMod)
{
	const std::vector<int> scales = selectedScales();
	if(scales.empty())
	{
		QMessageBox::warning(this, tr("Output scale not selected"), tr("Select at least one output scale."));
		return;
	}
	const std::vector<ResourcePath> resources = selectedResources();
	const std::vector<HighResMappingDefinition> mappings =
		mappingModel->selectedMappingsForResources(resources);
	if(resources.empty())
	{
		QMessageBox::warning(
			this,
			tr("No generation tasks selected"),
			tr("Select at least one file before starting generation.")
		);
		return;
	}

	const auto resourceAlgorithms = selectedResourceAlgorithms();
	bool needsRealEsrgan = false;
	QStringList unsupportedAlgorithms;
	for(const auto & [resource, algorithm] : resourceAlgorithms)
	{
		Q_UNUSED(resource);
		if(algorithm == HighResModGenerator::EAlgorithm::REALESRGAN)
			needsRealEsrgan = true;
		else
			unsupportedAlgorithms.push_back(algorithmDisplayName(algorithm));
	}
	unsupportedAlgorithms.removeDuplicates();
	if(!unsupportedAlgorithms.isEmpty())
	{
		QMessageBox::warning(
			this,
			tr("Unsupported algorithm"),
			tr("The new generator core does not implement: %1").arg(
				unsupportedAlgorithms.join(QStringLiteral(", "))
			)
		);
		return;
	}

	const auto algorithm = selectedAlgorithm();
	if(!mappings.empty()
		&& algorithm == HighResModGenerator::EAlgorithm::REALESRGAN)
	{
		needsRealEsrgan = true;
	}
	const QString targetMod = generatedModPathForSelection(algorithm);
	const QString outputModId = generatedModIdForSelection(algorithm);
	if(needsRealEsrgan && generationController->state.realEsrganModelDirectory.isEmpty())
	{
		QMessageBox::warning(this, tr("Real-ESRGAN models not found"), tr("The bundled Real-ESRGAN model files were not found."));
		return;
	}
	generationController->state.showLastRunSummary = false;
	updateEstimate();
	if(!checkAvailableDiskSpace(generationController->state.currentEstimateBytes))
		return;

	if(confirmExistingMod && QDir(targetMod).exists())
	{
		const auto result = QMessageBox::question(
			this,
			tr("Continue generated mod"),
			tr("A generated mod with this name already exists. Continue? Completed files are reused when their format is current; outdated files will be "
			   "replaced."),
			QMessageBox::Yes | QMessageBox::No,
			QMessageBox::Yes
		);
		if(result != QMessageBox::Yes)
			return;
	}

	generationController->state.runStartedAt = QDateTime::currentDateTime();
	generationController->state.runElapsedTimer.start();
	generationController->state.currentCompleted = 0;
	generationController->state.currentTotal = static_cast<int>(std::max<qint64>(0, generationController->state.currentTaskCount));
	generationController->state.currentResourceCompleted = 0;
	generationController->state.currentResourceTotal =
		static_cast<int>(std::max<qint64>(0, generationController->state.currentResourceUnitCount));
	generationController->state.currentAcceleration = -1.0;
	generationController->state.expectedFinishAt = QDateTime();
	generationController->state.frozenEstimateBytes = generationController->state.currentEstimateBytes;
	generationController->state.frozenEstimateMs = generationController->state.currentEstimateMs;
	const QString startTime = formatRunStartTime(generationController->state.runStartedAt);
	const QString expectedSummary = tr("output %1 | estimated time %2")
										.arg(formatEstimatedSize(generationController->state.frozenEstimateBytes))
										.arg(generationController->state.frozenEstimateMs > 0 ? formatEstimatedDuration(generationController->state.frozenEstimateMs) : tr("unknown"));
	logGlobal->info(
		"HD mod generation: start=%s expected %s",
		startTime.toStdString(),
		expectedSummary.toStdString()
	);
	progressBar->setRange(
		0,
		std::max(1, generationController->state.currentTotal)
	);
	progressBar->setValue(0);
	setStatusText(tr("Starting... output %1 | start %2").arg(formatEstimatedSize(generationController->state.frozenEstimateBytes), startTime));
	setBusy(true);
	resourceModel->generatedScaleMasks.clear();
	resourceModel->generatedResourceKeys.clear();

	HighResModGenerator::Options options;
	options.algorithm = algorithm;
	options.backendPath = generationController->state.realEsrganModelDirectory;
	options.selectedResources = resources;
	options.resourceSources = resourceModel->resourceSources;
	options.resourceCategoryPaths = resourceModel->selectedResourceCategoryPaths();
	options.resourceOutputModDirectories =
		resourceModel->selectedResourceOutputDirectories();
	options.sourceModOutputDirectories = selectedSourceSubmodDirectories();
	options.resourceAlgorithms = resourceAlgorithms;
	options.scales = scales;
	options.expectedDurationMs = generationController->state.frozenEstimateMs;
	options.totalWorkload = generationController->state.currentTotalWorkload;
	options.resourceWorkloads = generationController->state.currentResourceWorkloads;
	options.resourceUnits = generationController->state.currentResourceUnits;
	generationController->workerProcess->setExecutablePath(generationController->state.workerExecutablePath);
	generationController->workerProcess->setMappings(mappings);
	QString error;
	if(!generationController->workerProcess->start(
		   options,
		   targetMod,
		   outputModId,
		   generationController->state.sessionLogPath,
		   generationController->state.sessionCsvPath,
		   error
	   ))
	{
		generationFailed(error);
		return;
	}
	setStatusText(tr("Starting high-resolution generator core..."));
}


void HighResModDialog::cancelGeneration()
{
	if(!generationController->workerProcess->isRunning())
		return;

	setStatusText(tr("Canceling..."));
	cancelButton->setEnabled(false);
	generationController->workerProcess->cancel();
}


void HighResModDialog::updateProgress(int percent, const QString & status)
{
	if(generationController->state.currentTotal > 0)
	{
		progressBar->setRange(0, generationController->state.currentTotal);
		progressBar->setValue(
			std::clamp(
				generationController->state.currentCompleted,
				0,
				generationController->state.currentTotal
			)
		);
	}
	else
	{
		progressBar->setRange(0, 100);
		progressBar->setValue(std::clamp(percent, 0, 100));
	}
	setStatusText(status);
	updateElapsedTime();
	refreshDiagnostics();
}


void HighResModDialog::updateProgressDetails(int completed, int total, qint64 remainingMs, double acceleration)
{
	generationController->state.currentCompleted = std::max(0, completed);
	generationController->state.currentTotal = std::max(0, total);
	progressBar->setRange(0, std::max(1, generationController->state.currentTotal));
	progressBar->setValue(
		std::clamp(
			generationController->state.currentCompleted,
			0,
			generationController->state.currentTotal
		)
	);
	generationController->state.currentAcceleration = acceleration;
	if(remainingMs >= 0)
		generationController->state.expectedFinishAt = QDateTime::currentDateTime().addMSecs(remainingMs);
	else if(generationController->state.currentTotal > 0 && generationController->state.currentCompleted >= generationController->state.currentTotal)
		generationController->state.expectedFinishAt = QDateTime::currentDateTime();
	else
		generationController->state.expectedFinishAt = QDateTime();
	updateElapsedTime();
	updateEstimateLabel();
}


void HighResModDialog::generationFinished(const QString & modId)
{
	treeRefreshTimer->stop();
	resourceModel->generatedScaleMasks.clear();
	generationController->state.lastRunDurationMs = generationController->state.runStartedAt.isValid() ? std::max<qint64>(0, generationController->state.runStartedAt.msecsTo(QDateTime::currentDateTime())) : -1;
	generationController->state.lastRunSizeBytes = directorySizeBytes(
		QDir(generatedModPathForSelection(selectedAlgorithm()))
	);
	setBusy(false);
	estimateTimer->stop();
	generationController->state.showLastRunSummary = true;
	progressBar->setValue(progressBar->maximum());
	updateEstimateLabel();
	const QString actualSummary = tr("actual time %1 | size %2")
									  .arg(formatEstimatedDuration(generationController->state.lastRunDurationMs))
									  .arg(formatEstimatedSize(generationController->state.lastRunSizeBytes));
	logGlobal->info("HD mod generation: %s; %s", modId.toStdString(), actualSummary.toStdString());
	setStatusText(tr("Generated mod installed: %1 | %2").arg(modId, actualSummary));
	refreshGenerationStatus();
	refreshDiagnostics();
	QMessageBox::information(
		this,
		tr("HD mod generated"),
		tr("The generated mod was installed successfully: %1\n%2").arg(modId, actualSummary)
	);
}


void HighResModDialog::generationFailed(const QString & message)
{
	treeRefreshTimer->stop();
	resourceModel->generatedScaleMasks.clear();
	setBusy(false);
	progressBar->setRange(0, 100);
	progressBar->setValue(0);
	setStatusText(tr("Generation failed."));
	refreshGenerationStatus();
	refreshDiagnostics();
	QMessageBox::critical(this, tr("HD mod generation failed"), message);
}


void HighResModDialog::generationCanceled()
{
	treeRefreshTimer->stop();
	resourceModel->generatedScaleMasks.clear();
	setBusy(false);
	progressBar->setRange(0, 100);
	progressBar->setValue(0);
	setStatusText(tr("Generation canceled."));
	refreshGenerationStatus();
	refreshDiagnostics();
}
