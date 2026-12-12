/*
 * HighResGenerationControls.cpp, part of VCMI engine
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
#include "../mappings/HighResMappingDialog.h"
#include "../mappings/HighResMappingModel.h"
#include "../widgets/HighResWidgets.h"
#include "WorkerProcessController.h"

#include "../../core/editors/animation-mapping/AnimationMappingEditorServer.h"
#include "../../core/editors/cutout-boundary/CutoutBoundaryEditorServer.h"
#include "../../core/editors/def-pairing/DefPairingEditorServer.h"

#include <QProcess>
#include <QStandardPaths>
#include <QTcpSocket>
#include <QThread>

using namespace HighResUi;

namespace
{
constexpr quint16 contourEditorPort = 8775;

bool isContourEditorRunning()
{
	QTcpSocket socket;
	socket.connectToHost(QHostAddress::LocalHost, contourEditorPort);
	return socket.waitForConnected(120);
}

QString contourEditorScript()
{
	const QStringList candidates{
		QDir(QCoreApplication::applicationDirPath())
			.absoluteFilePath(QStringLiteral("../../serve_cprsmall_compare.py")),
		QDir::current().absoluteFilePath(
			QStringLiteral("build/serve_cprsmall_compare.py")
		),
		QDir::current().absoluteFilePath(
			QStringLiteral("serve_cprsmall_compare.py")
		),
	};
	for(const QString & candidate : candidates)
	{
		if(QFileInfo(candidate).isFile())
			return QDir::cleanPath(candidate);
	}
	return {};
}

bool ensureContourEditorRunning(QString & error)
{
	if(isContourEditorRunning())
		return true;

	const QString script = contourEditorScript();
	if(script.isEmpty())
	{
		error = QObject::tr("Could not find serve_cprsmall_compare.py.");
		return false;
	}
	QString python = QStandardPaths::findExecutable(QStringLiteral("pythonw"));
	if(python.isEmpty())
		python = QStandardPaths::findExecutable(QStringLiteral("python"));
	if(python.isEmpty())
	{
		error = QObject::tr("Could not find Python.");
		return false;
	}

	qint64 processId = 0;
	if(!QProcess::startDetached(
		python,
		{script},
		QFileInfo(script).absolutePath(),
		&processId
	))
	{
		error = QObject::tr("Failed to start the contour editor server.");
		return false;
	}
	for(int attempt = 0; attempt < 30; ++attempt)
	{
		QThread::msleep(100);
		QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
		if(isContourEditorRunning())
			return true;
	}
	error = QObject::tr(
		"The contour editor server did not start. Process ID: %1"
	).arg(processId);
	return false;
}
}

void HighResModDialog::updateEstimateLabel()
{
	if(generationController->state.showLastRunSummary && generationController->state.lastRunDurationMs >= 0 && generationController->state.lastRunSizeBytes >= 0)
	{
		estimateLabel->setText(
			tr("Last run: actual time %1 | output size %2")
				.arg(formatEstimatedDuration(generationController->state.lastRunDurationMs))
				.arg(formatEstimatedSize(generationController->state.lastRunSizeBytes))
		);
		return;
	}

	const std::vector<ResourcePath> resources = selectedResources();
	const qint64 displayedResourceCount =
		generationController->state.currentResourceUnitCount;
	const size_t activeMappings =
		mappingModel->selectedGroupCountForResources(resources);
	if(displayedResourceCount == 0)
	{
		estimateLabel->setText(
			tr("Resources %1 | Mappings %2 | Tasks %3 | Output %4 | Time %5")
				.arg(0)
				.arg(0)
				.arg(0)
				.arg(QStringLiteral("-"))
				.arg(QStringLiteral("-"))
		);
		return;
	}
	QString timeText;
	if(selectionLocked)
	{
		const QString finish = generationController->state.expectedFinishAt.isValid()
			? formatRunStartTime(generationController->state.expectedFinishAt)
			: tr("pending measurement");
		estimateLabel->setText(
			tr("Resources %1 | Mappings %2 | Tasks %3 | Output %4 | Start %5 | Finish %6")
				.arg(displayedResourceCount)
				.arg(activeMappings)
				.arg(generationController->state.currentTaskCount)
				.arg(formatEstimatedSize(generationController->state.frozenEstimateBytes))
				.arg(formatRunStartTime(generationController->state.runStartedAt))
				.arg(finish)
		);
		return;
	}
	else if(generationController->state.currentEstimateMs > 0)
	{
		QString duration = formatEstimatedDuration(generationController->state.currentEstimateMs);
		if(generationController->state.benchmarkRunning)
			timeText = tr("Time %1 (calibrating)").arg(duration);
		else if(generationController->state.benchmarkFailed)
			timeText = tr("Time %1 (reference)").arg(duration);
		else
			timeText = tr("Time %1").arg(duration);
	}
	else if(generationController->state.benchmarkRunning)
		timeText = tr("Calibrating...");
	else
		timeText = tr("Timing failed");
	estimateLabel->setText(
		tr("Resources %1 | Mappings %2 | Tasks %3 | Output %4 | %5")
			.arg(displayedResourceCount)
			.arg(activeMappings)
			.arg(generationController->state.currentTaskCount)
			.arg(formatEstimatedSize(generationController->state.currentEstimateBytes))
			.arg(timeText)
	);
}


void HighResModDialog::updateElapsedTime()
{
	if(!selectionLocked || !generationController->state.runElapsedTimer.isValid())
	{
		progressBar->clearGenerationMetrics();
		return;
	}

	const QDateTime now = QDateTime::currentDateTime();
	qint64 remainingMs = generationController->state.expectedFinishAt.isValid()
		? std::max<qint64>(0, now.msecsTo(generationController->state.expectedFinishAt))
		: -1;
	if(progressBar->value() >= progressBar->maximum())
		remainingMs = 0;

	QString center;
	if(generationController->state.currentResourceTotal > 0)
		center = tr("Resources %1/%2")
			.arg(generationController->state.currentResourceCompleted)
			.arg(generationController->state.currentResourceTotal);
	progressBar->setGenerationMetrics(
		tr("Elapsed %1").arg(formatEstimatedDuration(std::max<qint64>(0, generationController->state.runElapsedTimer.elapsed()))),
		center,
		remainingMs >= 0
			? tr("ETA %1").arg(formatEstimatedDuration(remainingMs))
			: tr("ETA --")
	);
}


void HighResModDialog::updateStartButtonState()
{
	startButton->setEnabled(
		resourceModel->treeReady && !generationController->workerProcess->isRunning() && !generationController->state.benchmarkRunning
		&& !resourceModel->selectedResourceKeys.isEmpty()
		&& !selectedScales().empty()
	);
	updateMappingButton();
	scheduleEstimate();
}


void HighResModDialog::setStatusText(const QString & status)
{
	currentStatus = status;
	QString display = status.simplified();
	progressBar->setStatusText(display);
	progressBar->setToolTip(display);
}


void HighResModDialog::logStartupInfo(const QString & message) const
{
	QMetaObject::invokeMethod(
		generationController->generator,
		[generator = generationController->generator, message]()
		{
			generator->logSessionInfo(message);
		},
		Qt::QueuedConnection
	);
}


void HighResModDialog::benchmarkPerformance()
{
	generationController->state.benchmarkRunning = true;
	generationController->state.benchmarkSucceeded = false;
	generationController->state.benchmarkFailed = false;
	if(generationController->state.realEsrganModelDirectory.isEmpty())
	{
		generationController->state.benchmarkRunning = false;
		generationController->state.benchmarkFailed = true;
		setStatusText(tr("Performance benchmark failed; using reference timing."));
		updateStartButtonState();
		return;
	}

	setStatusText(tr("Benchmarking the current Real-ESRGAN backend..."));
	QMetaObject::invokeMethod(
		generationController->generator,
		[generator = generationController->generator, modelDirectory = generationController->state.realEsrganModelDirectory]()
		{
			generator->benchmark(modelDirectory);
		},
		Qt::QueuedConnection
	);
}


void HighResModDialog::openAnimationMappingEditor()
{
	if(!animationMappingServer)
		animationMappingServer = new AnimationMappingEditorServer(qApp);
	QWidget * messageParent = QApplication::activeModalWidget();
	if(messageParent == nullptr)
		messageParent = this;

	QString error;
	if(!animationMappingServer->start(error))
	{
		QMessageBox::critical(
			messageParent,
			tr("Animation frame mapping"),
			tr("Failed to start the local mapping page: %1").arg(error)
		);
		return;
	}
	if(!QDesktopServices::openUrl(animationMappingServer->url()))
	{
		QMessageBox::warning(
			messageParent,
			tr("Animation frame mapping"),
			tr("Failed to open the mapping page in the default browser.")
		);
	}
}

void HighResModDialog::openDefPairingEditor(
	std::optional<ResourcePath> initialTarget,
	const QString & sourcePath,
	const QString & sourceEntry
)
{
	if(!defPairingServer)
	{
		defPairingServer = new DefPairingEditorServer(qApp);
	}
	defPairingServer->setManualCutoutHandler(
		[this](const ResourcePath &, int frame)
		{
			openManualContourEditor(frame);
		}
	);
	if(initialTarget)
	{
		defPairingServer->setTargetResource(
			*initialTarget,
			sourcePath,
			sourceEntry
		);
	}
	QWidget * messageParent = QApplication::activeModalWidget();
	if(messageParent == nullptr)
		messageParent = this;

	QString error;
	if(!defPairingServer->start(error))
	{
		QMessageBox::critical(
			messageParent,
			tr("DEF pairing"),
			tr("Failed to start the local DEF pairing page: %1").arg(error)
		);
		return;
	}
	if(!QDesktopServices::openUrl(defPairingServer->url()))
	{
		QMessageBox::warning(
			messageParent,
			tr("DEF pairing"),
			tr("Failed to open the DEF pairing page in the default browser.")
		);
	}
}

void HighResModDialog::setDefPairingSource(
	const ResourcePath & source,
	const QString & sourcePath,
	const QString & sourceEntry
)
{
	if(!defPairingServer || !defPairingServer->isStarted())
		return;
	defPairingServer->setSourceResource(source, sourcePath, sourceEntry);
	if(!QDesktopServices::openUrl(defPairingServer->url()))
	{
		QMessageBox::warning(
			this,
			tr("DEF pairing"),
			tr("Failed to open the DEF pairing page in the default browser.")
		);
	}
}

void HighResModDialog::openCutoutBoundaryEditor(
	const ResourcePath & source,
	int frame
)
{
	if(cutoutBoundaryServer != nullptr)
		delete cutoutBoundaryServer;
	const HighResModGenerator::ForegroundCutoutSource extra{
		source,
		{},
		4,
	};
	cutoutBoundaryServer = new CutoutBoundaryEditorServer(
		defaultRealEsrganModelDirectory(),
		{extra},
		qApp
	);
	QWidget * messageParent = QApplication::activeModalWidget();
	if(messageParent == nullptr)
		messageParent = this;
	QString error;
	if(!cutoutBoundaryServer->start(error))
	{
		QMessageBox::critical(
			messageParent,
			tr("Manual cutout"),
			tr("Failed to start the local cutout editor: %1").arg(error)
		);
		return;
	}
	QUrl url = cutoutBoundaryServer->url();
	url.setQuery(QStringLiteral("frame=%1").arg(frame));
	if(!QDesktopServices::openUrl(url))
	{
		QMessageBox::warning(
			messageParent,
			tr("Manual cutout"),
			tr("Failed to open the cutout editor in the default browser.")
		);
	}
}

void HighResModDialog::openManualContourEditor(int frame)
{
	QWidget * messageParent = QApplication::activeModalWidget();
	if(messageParent == nullptr)
		messageParent = this;

	QString error;
	if(!ensureContourEditorRunning(error))
	{
		QMessageBox::critical(
			messageParent,
			tr("Manual cutout"),
			tr("Failed to start the contour editor: %1").arg(error)
		);
		return;
	}
	QUrl url(QStringLiteral(
		"http://127.0.0.1:8775/cprsmall-contour-snap-editor.html"
	));
	url.setQuery(QStringLiteral("frame=%1").arg(std::max(0, frame)));
	if(!QDesktopServices::openUrl(url))
	{
		QMessageBox::warning(
			messageParent,
			tr("Manual cutout"),
			tr("Failed to open the contour editor in the default browser.")
		);
	}
}

void HighResModDialog::openMappingSelection(
	std::optional<ResourcePath> initialSource
)
{
	HighResMappingDialog dialog(
		*mappingModel,
		[this]()
		{
			openAnimationMappingEditor();
		},
		[this](const ResourcePath & source)
		{
			openCutoutBoundaryEditor(source);
		},
		std::move(initialSource),
		this
	);
	if(dialog.exec() != QDialog::Accepted)
		return;
	*mappingModel = dialog.resultModel();
	mappingModel->setSelectedGroupIds(dialog.selectedGroupIds());
	mappingModel->saveSelection();
	QString saveError;
	if(!mappingModel->saveUserMappings(saveError))
	{
		QMessageBox::warning(
			this,
			tr("Generation mappings"),
			tr("Could not save the mapping configuration: %1").arg(saveError)
		);
	}
	updateStartButtonState();
}

void HighResModDialog::updateMappingButton()
{
	const std::vector<ResourcePath> resources = selectedResources();
	const size_t checkedGroups = mappingModel->selectedGroupCount();
	const size_t groups =
		mappingModel->selectedGroupCountForResources(resources);
	const size_t rules =
		mappingModel->selectedRuleCountForResources(resources);
	mappingSelectionButton->setText(
		checkedGroups == 0
			? tr("Mappings")
			: groups == checkedGroups
				? tr("Mappings (%1)").arg(groups)
				: tr("Mappings (%1/%2)").arg(groups).arg(checkedGroups)
	);
	mappingSelectionButton->setToolTip(
		tr(
			"%1 active mapping group(s), %2 frame rule(s). "
			"%3 group(s) are checked, but mappings run only for targets selected in the file list."
		)
			.arg(groups)
			.arg(rules)
			.arg(checkedGroups)
	);
}


void HighResModDialog::setBusy(bool busy)
{
	selectionLocked = busy;
	scale2CheckBox->setEnabled(!busy);
	scale3CheckBox->setEnabled(!busy);
	scale4CheckBox->setEnabled(!busy);
	sourceModCombo->setEnabled(!busy && !sourceLoading);
	categoryTree->setEnabled(resourceModel->treeReady);
	saveTreeButton->setEnabled(resourceModel->treeReady && !busy && isDataSourceSelected());
	mappingSelectionButton->setEnabled(!busy);
	resourceTable->setEnabled(true);
	previewScrollArea->setEnabled(true);
	previewZoom->setEnabled(true);
	estimateLabel->setEnabled(!busy);
	startButton->setEnabled(false);
	cancelButton->setEnabled(busy);
	setSelectionLocked(busy);
	updateElapsedTime();
	if(busy)
		updateEstimateLabel();
	updatePreviewPlaybackControls();
	if(!busy)
	{
		updateStartButtonState();
		if(resourceTable->currentRow() >= 0)
			resourceSelected(resourceTable->currentRow(), 0);
	}
}


void HighResModDialog::setSelectionLocked(bool locked)
{
	selectionLocked = locked;
	sourceModCombo->setEnabled(!locked && !sourceLoading);
	categoryTree->setEnabled(resourceModel->treeReady);
	saveTreeButton->setEnabled(resourceModel->treeReady && !locked && isDataSourceSelected());
	selectRecommendedTreeButton->setEnabled(resourceModel->treeReady && !locked);
	resourceTable->setEnabled(true);
	static_cast<SelectionTreeWidget *>(categoryTree)->setCheckboxLocked(locked);
	if(!locked)
	{
		updateResourceTableHeaderState();
		if(resourceModel->treeReady)
			refreshGenerationStatus();
		return;
	}
	updateResourceTableHeaderState();
}
