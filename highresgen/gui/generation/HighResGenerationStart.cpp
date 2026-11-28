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
#include "../widgets/HighResWidgets.h"
#include "WorkerProcessController.h"

#include "../../core/editors/animation-mapping/AnimationMappingEditorServer.h"

using namespace HighResUi;

HighResModGenerator::EAlgorithm HighResModDialog::selectedAlgorithm() const
{
	return HighResModGenerator::EAlgorithm::REALESRGAN;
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


HighResModGenerator::EFaceRestorationDevice HighResModDialog::selectedFaceRestorationDevice() const
{
	bool valid = false;
	const int value = faceRestorationDeviceComboBox->currentData().toInt(&valid);
	if(!valid)
		return HighResModGenerator::EFaceRestorationDevice::AUTO;
	switch(static_cast<HighResModGenerator::EFaceRestorationDevice>(value))
	{
	case HighResModGenerator::EFaceRestorationDevice::GPU:
		return HighResModGenerator::EFaceRestorationDevice::GPU;
	case HighResModGenerator::EFaceRestorationDevice::CPU:
		return HighResModGenerator::EFaceRestorationDevice::CPU;
	case HighResModGenerator::EFaceRestorationDevice::AUTO:
	default:
		return HighResModGenerator::EFaceRestorationDevice::AUTO;
	}
}


QString HighResModDialog::defaultBackendPath() const
{
	const QDir applicationDir(QCoreApplication::applicationDirPath());
	const QString bundledExecutable = applicationDir.filePath("highres/realesrgan/realesrgan-ncnn-vulkan.exe");
	if(QFileInfo::exists(bundledExecutable))
		return bundledExecutable;
	return {};
}


void HighResModDialog::chooseWorkerExecutable()
{
	const QString selected = QFileDialog::getOpenFileName(
		this,
		tr("Select high-resolution generator worker"),
		generationController->state.workerExecutablePath,
		tr("Executable files (*.exe);;All files (*)")
	);
	if(selected.isEmpty())
		return;

	generationController->workerProcess->setExecutablePath(selected);
	generationController->state.workerExecutablePath = generationController->workerProcess->executablePath();
	workerPathButton->setToolTip(tr("Worker executable: %1").arg(generationController->state.workerExecutablePath));
	updateStartButtonState();
}


bool HighResModDialog::checkAvailableDiskSpace(qint64 estimatedBytes)
{
	const QString targetPath = HighResModGenerator::generatedModPath(selectedAlgorithm());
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


void HighResModDialog::multithreadingToggled(bool checked)
{
	generationController->state.multithreadingReady = false;
	generationController->state.startPendingForMultithreading = false;
	scheduleEstimate();
	updateStartButtonState();
	if(!checked)
	{
		setStatusText(tr("Second GPU instance disabled: using 4 CPU workers and 1 GPU instance."));
		return;
	}
	if(generationController->state.realEsrganPath.isEmpty())
	{
		const QSignalBlocker blocker(multithreadCheckBox);
		multithreadCheckBox->setChecked(false);
		return;
	}

	setStatusText(
		generationController->state.cpuBackendActive ? tr("Preparing the second Real-ESRGAN CPU instance...") : tr("Preparing the second Real-ESRGAN instance...")
	);
	QMetaObject::invokeMethod(
		generationController->generator,
		[generator = generationController->generator, backendPath = generationController->state.realEsrganPath]()
		{
			generator->prepareMultithreading(backendPath);
		},
		Qt::QueuedConnection
	);
}


void HighResModDialog::startGeneration()
{
	const std::vector<int> scales = selectedScales();
	if(scales.empty())
	{
		QMessageBox::warning(this, tr("Output scale not selected"), tr("Select at least one output scale."));
		return;
	}
	if(generationController->state.realEsrganPath.isEmpty())
	{
		QMessageBox::warning(this, tr("Real-ESRGAN not found"), tr("The bundled Real-ESRGAN executable was not found."));
		return;
	}

	const std::vector<ResourcePath> resources = selectedResources();
	if(resources.empty())
	{
		QMessageBox::warning(this, tr("No resources selected"), tr("Select at least one resource."));
		return;
	}
	if(multithreadCheckBox->isChecked() && !generationController->state.multithreadingReady)
	{
		generationController->state.startPendingForMultithreading = true;
		startButton->setEnabled(false);
		setStatusText(tr("Waiting for the second Real-ESRGAN instance..."));
		QMetaObject::invokeMethod(
			generationController->generator,
			[generator = generationController->generator, backendPath = generationController->state.realEsrganPath]()
			{
				generator->prepareMultithreading(backendPath);
			},
			Qt::QueuedConnection
		);
		return;
	}
	const auto algorithm = HighResModGenerator::EAlgorithm::REALESRGAN;
	const QString targetMod = HighResModGenerator::generatedModPath(algorithm);
	generationController->state.showLastRunSummary = false;
	updateEstimate();
	if(!checkAvailableDiskSpace(generationController->state.currentEstimateBytes))
		return;

	if(QDir(targetMod).exists())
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
	progressBar->setValue(0);
	setStatusText(tr("Starting... output %1 | start %2").arg(formatEstimatedSize(generationController->state.frozenEstimateBytes), startTime));
	generationController->state.lastGenerationResources = resources;
	generationController->state.lastGenerationScales = scales;
	setBusy(true);
	resourceModel->generatedScaleMasks.clear();
	resourceModel->generatedResourceKeys.clear();

	HighResModGenerator::Options options;
	options.algorithm = algorithm;
	options.backendPath = generationController->state.realEsrganPath;
	options.selectedResources = resources;
	options.scales = scales;
	options.expectedDurationMs = generationController->state.frozenEstimateMs;
	options.totalWorkload = generationController->state.currentTotalWorkload;
	options.resourceWorkloads = generationController->state.currentResourceWorkloads;
	options.multithreaded = multithreadCheckBox->isChecked();
	options.faceRestoration = faceRestorationCheckBox->isChecked();
	options.faceRestorationDevice = selectedFaceRestorationDevice();
	options.faceRestorationModelPath = GFPGANFaceRestorer::findModelPath(generationController->state.realEsrganPath);
	generationController->workerProcess->setExecutablePath(generationController->state.workerExecutablePath);
	QString error;
	if(!generationController->workerProcess->start(
		   options,
		   HighResModGenerator::generatedModPath(options.algorithm),
		   generationController->state.sessionLogPath,
		   generationController->state.sessionCsvPath,
		   error
	   ))
	{
		generationFailed(error);
		return;
	}
	setStatusText(tr("Starting high-resolution generator worker..."));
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
	progressBar->setValue(percent);
	setStatusText(status);
	updateElapsedTime();
	refreshDiagnostics();
}


void HighResModDialog::updateProgressDetails(int completed, int total, qint64 remainingMs, double acceleration)
{
	generationController->state.currentCompleted = std::max(0, completed);
	generationController->state.currentTotal = std::max(0, total);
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
	generationController->state.lastRunSizeBytes = 0;
	for(const ResourcePath & resource : generationController->state.lastGenerationResources)
	{
		generationController->state.lastRunSizeBytes += HighResModGenerator::generatedResourceSize(
			resource,
			selectedAlgorithm(),
			generationController->state.lastGenerationScales
		);
	}
	setBusy(false);
	estimateTimer->stop();
	generationController->state.showLastRunSummary = true;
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
	progressBar->setValue(0);
	setStatusText(tr("Generation canceled."));
	refreshGenerationStatus();
	refreshDiagnostics();
}
