/*
 * HighResBackendPipeline.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "../HighResModGenerator.h"
#include "../internal/HighResGenerationInternal.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QProcess>

#include <algorithm>

using namespace HighResGenerationInternal;
QString HighResModGenerator::findPythonExecutable() const
{
	const QString environmentPython = qEnvironmentVariable("VCMI_PYTHON");
	if(!environmentPython.isEmpty() && QFileInfo(environmentPython).isFile())
		return environmentPython;

	const QDir applicationDir(QCoreApplication::applicationDirPath());
	for(const QString & executable : {applicationDir.filePath("python.exe"), applicationDir.filePath("python3"), applicationDir.filePath("python")})
	{
		if(QFileInfo(executable).isFile())
			return executable;
	}

	const QDir localPrograms(qEnvironmentVariable("LOCALAPPDATA") + "/Programs/Python");
	for(const QString & version : {QStringLiteral("Python313"), QStringLiteral("Python312"), QStringLiteral("Python311")})
	{
		const QString executable = localPrograms.filePath(version + "/python.exe");
		if(QFileInfo(executable).isFile())
			return executable;
	}

	for(const QString & executable : {QStringLiteral("python"), QStringLiteral("python3")})
	{
		const QString result = QStandardPaths::findExecutable(executable);
		if(!result.isEmpty())
			return result;
	}
	return {};
}

QString HighResModGenerator::backendResultFileName(const QString & contentHash)
{
	return contentHash.toUpper() + ".PNG";
}

int HighResModGenerator::backendScale() const
{
	return currentOptions.algorithm == EAlgorithm::REALESRGAN ? 4 : currentScale();
}

int HighResModGenerator::currentScale() const
{
	return selectedScales.at(scaleIndex);
}

int HighResModGenerator::backendProgressStart() const
{
	if(currentOptions.algorithm == EAlgorithm::REALESRGAN)
		return 10;
	constexpr int stageStart = 10;
	constexpr int stageEnd = 99;
	const int stageSpan = (stageEnd - stageStart) / static_cast<int>(selectedScales.size());
	return stageStart + scaleIndex * stageSpan;
}

int HighResModGenerator::backendProgressEnd() const
{
	if(currentOptions.algorithm == EAlgorithm::REALESRGAN)
		return 45;
	constexpr int stageStart = 10;
	constexpr int stageEnd = 99;
	const int stageSpan = (stageEnd - stageStart) / static_cast<int>(selectedScales.size());
	return backendProgressStart() + stageSpan * 3 / 4;
}

int HighResModGenerator::finalizeProgressStart() const
{
	return backendProgressEnd();
}

int HighResModGenerator::finalizeProgressEnd() const
{
	if(currentOptions.algorithm == EAlgorithm::REALESRGAN)
		return 99;
	constexpr int stageStart = 10;
	constexpr int stageEnd = 99;
	const int stageSpan = (stageEnd - stageStart) / static_cast<int>(selectedScales.size());
	return scaleIndex + 1 == static_cast<int>(selectedScales.size()) ? stageEnd : backendProgressStart() + stageSpan;
}

QString HighResModGenerator::cacheModelDirectory(int resultScale) const
{
	const QString modelKey = currentOptions.algorithm == EAlgorithm::REALESRGAN
		? QStringLiteral("realesrgan-x4plus-v1")
		: QStringLiteral("diffbir-v2.1-spaced50-fp32-cfg4-x%1").arg(resultScale);
	return QDir(cacheDir).filePath(modelKey);
}

QString HighResModGenerator::cacheResultPath(const QString & contentHash, int resultScale) const
{
	return QDir(cacheModelDirectory(resultScale)).filePath(backendResultFileName(contentHash));
}

QString HighResModGenerator::resultPathForScale(const PreparedImage & prepared, int resultScale) const
{
	const QString generatedPath = QDir(outputDir).filePath(backendResultFileName(prepared.contentHash));
	if(QFileInfo::exists(generatedPath))
		return generatedPath;

	const QString cachedPath = cacheResultPath(prepared.contentHash, resultScale);
	if(QFileInfo::exists(cachedPath))
		return cachedPath;
	return generatedPath;
}

bool HighResModGenerator::isCachedResultValid(const QString & contentHash, int resultScale, const QSize & sourceSize)
{
	const QString path = cacheResultPath(contentHash, resultScale);
	if(!QFileInfo::exists(path))
		return false;

	QImageReader reader(path);
	reader.setDecideFormatFromContent(true);
	const QSize expectedSize(sourceSize.width() * resultScale, sourceSize.height() * resultScale);
	if(reader.canRead() && reader.size() == expectedSize)
		return true;

	logGlobal->warn("HD mod generation: removing invalid cached result %s", path.toStdString());
	if(!QFile::remove(path))
		logGlobal->warn("HD mod generation: failed to remove invalid cached result %s", path.toStdString());
	return false;
}

bool HighResModGenerator::needsBackendInput(const QString & contentHash, const QSize & sourceSize)
{
	if(currentOptions.algorithm == EAlgorithm::REALESRGAN)
		return !isCachedResultValid(contentHash, 4, sourceSize);

	for(int scale : selectedScales)
	{
		if(!isCachedResultValid(contentHash, scale, sourceSize))
			return true;
	}
	return false;
}

void HighResModGenerator::startPreparedGeneration()
{
	if(!running)
		return;
	if(cancelRequested)
	{
		finishCanceled();
		return;
	}

	if(preparePhaseTimer.isValid())
	{
		const qint64 prepareDuration = preparePhaseTimer.elapsed();
		endLoggedOperation(QStringLiteral("prepare"), prepareDuration, QStringLiteral("complete"));
		preparePhaseTimer.invalidate();
	}

	if(preparedImages.empty())
	{
		if(skippedOutputCount == 0 || failedInputCount > 0)
		{
			finishWithError(tr("No image resources or animation frames could be decoded."));
			return;
		}

		for(int scale : selectedScales)
		{
			if(!writeAnimationLayouts(scale))
			{
				finishWithError(tr("Failed to write generated animation layouts."));
				return;
			}
		}
		if(!writeModJson())
		{
			finishWithError(tr("Failed to write mod.json in the generated mod."));
			return;
		}
		finishGenerationSuccess();
		return;
	}

	updateHistoricalProjection();
	emitProgress(
		10,
		tr("Prepared %1 image(s), %2 unique image(s), and %3 animation(s). Starting %4.")
			.arg(preparedImages.size())
			.arg(preparedContentHashes.size())
			.arg(preparedAnimations.size())
			.arg(currentOptions.algorithm == EAlgorithm::REALESRGAN ? tr("Real-ESRGAN") : tr("DiffBIR"))
	);
	startBackend();
}

void HighResModGenerator::prepareBackendQueue()
{
	backendHashes.clear();
	QSet<QString> checkedHashes;
	const int resultScale = backendScale();
	for(const PreparedImage & prepared : preparedImages)
	{
		if(checkedHashes.contains(prepared.contentHash))
			continue;
		checkedHashes.insert(prepared.contentHash);
		if(!isCachedResultValid(prepared.contentHash, resultScale, prepared.sourceSize))
			backendHashes.insert(prepared.contentHash);
	}

	backendInputDir = QDir(tempRoot).filePath(QStringLiteral("backend-input-%1x").arg(resultScale));
	if(QDir(backendInputDir).exists() && !QDir(backendInputDir).removeRecursively())
	{
		finishWithError(tr("Failed to clean temporary backend input directory: %1").arg(backendInputDir));
		return;
	}
	if(backendHashes.empty())
		return;
	if(!QDir().mkpath(backendInputDir))
	{
		finishWithError(tr("Failed to create temporary backend input directory: %1").arg(backendInputDir));
		return;
	}

	for(const QString & contentHash : backendHashes)
	{
		const QString sourcePath = QDir(inputDir).filePath(backendResultFileName(contentHash));
		const QString destinationPath = QDir(backendInputDir).filePath(backendResultFileName(contentHash));
		if(!QFileInfo::exists(sourcePath) || !QFile::copy(sourcePath, destinationPath))
		{
			finishWithError(tr("Failed to prepare backend input for cached image %1.").arg(contentHash));
			return;
		}
	}
}

void HighResModGenerator::cacheBackendOutputs()
{
	const int resultScale = backendScale();
	for(const QString & contentHash : backendHashes)
	{
		const QString generatedPath = QDir(outputDir).filePath(backendResultFileName(contentHash));
		const QString cachedPath = cacheResultPath(contentHash, resultScale);
		if(!QFileInfo::exists(generatedPath))
			continue;
		if(QFileInfo(generatedPath) == QFileInfo(cachedPath))
			continue;

		if(!QDir().mkpath(QFileInfo(cachedPath).absolutePath()))
		{
			logGlobal->warn("HD mod generation: failed to create cache directory for %s", cachedPath.toStdString());
			continue;
		}
		if(QFileInfo::exists(cachedPath) && !QFile::remove(cachedPath))
		{
			logGlobal->warn("HD mod generation: failed to replace cached result %s", cachedPath.toStdString());
			continue;
		}
		if(!QDir().rename(generatedPath, cachedPath))
			logGlobal->warn("HD mod generation: failed to cache result %s", cachedPath.toStdString());
	}
}

void HighResModGenerator::startBackend()
{
	if(cancelRequested)
	{
		finishCanceled();
		return;
	}

	const int resultScale = backendScale();
	lastBackendProgressLogged = -1;
	outputDir = cacheModelDirectory(resultScale);
	if(!QDir().mkpath(outputDir))
	{
		finishWithError(tr("Failed to create backend cache directory: %1").arg(outputDir));
		return;
	}

	prepareBackendQueue();
	if(!running)
		return;

	expectedOutputCount = backendHashes.size();
	if(backendHashes.empty())
	{
		beginLoggedOperation(QStringLiteral("backend-x%1").arg(resultScale));
		endLoggedOperation(QStringLiteral("backend-x%1").arg(resultScale), 0, QStringLiteral("cache"));
		emitProgress(
			backendProgressStart(),
			tr("All images are available in the cache for x%1.").arg(resultScale)
		);
		finalizeIndex = 0;
		finalizePhaseTimer.start();
		beginLoggedOperation(
			currentOptions.algorithm == EAlgorithm::REALESRGAN
				? finalizeOperationName(selectedScales)
				: QStringLiteral("finalize-x%1").arg(resultScale)
		);
		QTimer::singleShot(0, this, &HighResModGenerator::finalizeNext);
		return;
	}

	QSet<QString> uniqueHashes;
	for(const PreparedImage & prepared : preparedImages)
		uniqueHashes.insert(prepared.contentHash);
	const int reusedCount = uniqueHashes.size() - backendHashes.size();
	if(reusedCount > 0)
	{
		logGlobal->info(
			"HD mod generation: reusing %d cached image(s), upscaling %d image(s)",
			reusedCount,
			backendHashes.size()
		);
	}

	processLog.clear();
	process->setProcessChannelMode(QProcess::SeparateChannels);
	process->setWorkingDirectory(
		currentOptions.algorithm == EAlgorithm::REALESRGAN ? QFileInfo(currentOptions.backendPath).absolutePath() : currentOptions.backendPath
	);

	if(currentOptions.algorithm == EAlgorithm::REALESRGAN)
	{
		QStringList arguments = {
			"-i",
			backendInputDir,
			"-o",
			outputDir,
			"-s",
			"4",
			"-f",
			"png",
			"-n",
			"realesrgan-x4plus",
			"-v"
		};

		const QString modelDir = QDir(QFileInfo(currentOptions.backendPath).absolutePath()).filePath("models");
		if(QDir(modelDir).exists())
		{
			arguments << "-m" << modelDir;
		}

		process->setProgram(currentOptions.backendPath);
		process->setArguments(arguments);
	}
	else
	{
		const QStringList arguments = {"-u",           "inference.py",
									   "--task",       "sr",
									   "--upscale",    QString::number(currentScale()),
									   "--version",    "v2.1",
									   "--sampler",    "spaced",
									   "--steps",      "50",
									   "--captioner",  "none",
									   "--pos_prompt", "",
									   "--neg_prompt", "low quality, blurry, low-resolution, noisy, unsharp, weird textures",
									   "--cfg_scale",  "4",
									   "--input",      backendInputDir,
									   "--output",     outputDir,
									   "--device",     "cuda",
									   "--precision",  "fp32"};

		process->setProgram(findPythonExecutable());
		process->setArguments(arguments);
	}

	backendTimer.start();
	beginLoggedOperation(QStringLiteral("backend-x%1").arg(resultScale));
	emitProgress(backendProgressStart(), tr("Starting image upscaler for x%1...").arg(resultScale));
	process->start();
	if(!process->waitForStarted(5000))
	{
		finishWithError(tr("Failed to start the image upscaler: %1").arg(process->errorString()));
		return;
	}
	pollTimer->start();
}

void HighResModGenerator::pollBackendOutput()
{
	if(!running.load())
		return;
	if(cancelRequested.load())
	{
		if(process->state() != QProcess::NotRunning)
			process->kill();
		finishCanceled();
		return;
	}
	if(process->state() == QProcess::NotRunning)
		return;

	int completed = 0;
	const QDir output(outputDir);
	for(const QString & contentHash : backendHashes)
	{
		if(QFileInfo::exists(output.filePath(backendResultFileName(contentHash))))
			++completed;
	}

	const int rangeStart = backendProgressStart();
	const int rangeEnd = backendProgressEnd();
	const int percent = expectedOutputCount == 0 ? rangeStart : rangeStart + completed * (rangeEnd - rangeStart) / expectedOutputCount;
	if(completed != lastBackendProgressLogged)
	{
		appendGenerationTextLog(
			QStringLiteral("  PROGRESS backend-x%1 completed=%2/%3 elapsed_ms=%4")
				.arg(backendScale())
				.arg(completed)
				.arg(expectedOutputCount)
				.arg(backendTimer.elapsed())
		);
		lastBackendProgressLogged = completed;
	}
	emitProgress(percent, tr("Upscaling images to x%1... %2/%3").arg(backendScale()).arg(completed).arg(expectedOutputCount));
}

void HighResModGenerator::backendFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
	if(!running.load())
		return;

	pollTimer->stop();
	if(cancelRequested.load())
	{
		finishCanceled();
		return;
	}
	if(exitStatus != QProcess::NormalExit || exitCode != 0)
	{
		QString details = processLog.trimmed();
		if(details.size() > 4000)
			details = details.right(4000);
		finishWithError(details.isEmpty() ? tr("The image upscaler exited with code %1.").arg(exitCode) : tr("The image upscaler failed:\n%1").arg(details));
		return;
	}

	QStringList missing;
	const QDir output(outputDir);
	for(const QString & contentHash : backendHashes)
	{
		const QString name = backendResultFileName(contentHash);
		if(!QFileInfo::exists(output.filePath(name)))
			missing.push_back(name);
	}

	if(!missing.empty())
	{
		QString details = missing.mid(0, 10).join(", ");
		if(missing.size() > 10)
			details += ", ...";
		finishWithError(tr("The image upscaler did not produce all expected files: %1").arg(details));
		return;
	}

	updateBackendGpu();
	refreshHardwareProfile();
	logHardwareProfile(QStringLiteral("backend"));
	cacheBackendOutputs();

	const qint64 backendElapsed = backendTimer.nsecsElapsed();
	endLoggedOperation(QStringLiteral("backend-x%1").arg(backendScale()), backendElapsed, QStringLiteral("complete"));
	backendTimer.invalidate();
	qint64 totalPixels = 0;
	QSet<QString> countedHashes;
	for(const PreparedImage & item : preparedImages)
	{
		if(backendHashes.contains(item.contentHash) && !countedHashes.contains(item.contentHash))
		{
			totalPixels += item.pixelCount;
			countedHashes.insert(item.contentHash);
		}
	}
	QSet<QString> assignedHashes;
	for(PreparedImage & item : preparedImages)
	{
		if(!backendHashes.contains(item.contentHash))
		{
			item.backendX4Ns = -1;
			continue;
		}

		const qint64 distributed = totalPixels > 0
			? backendElapsed * item.pixelCount / totalPixels
			: backendElapsed / std::max(1, static_cast<int>(backendHashes.size()));
		if(assignedHashes.contains(item.contentHash))
			item.backendX4Ns = -1;
		else
		{
			item.backendX4Ns = distributed;
			assignedHashes.insert(item.contentHash);
		}
	}

	emitProgress(finalizeProgressStart(), tr("Preparing x%1 images for the generated mod...").arg(backendScale()));
	finalizePhaseTimer.start();
	beginLoggedOperation(
		currentOptions.algorithm == EAlgorithm::REALESRGAN
			? finalizeOperationName(selectedScales)
			: QStringLiteral("finalize-x%1").arg(currentScale())
	);
	finalizeIndex = 0;
	QTimer::singleShot(0, this, &HighResModGenerator::finalizeNext);
}
