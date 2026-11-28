/*
 * HighResInferenceSetup.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "../internal/HighResGenerationCommon.h"

using namespace HighResGenerationInternal;

bool HighResModGenerator::ensureInferencePool(
	int count,
	const QString & modelDirectory,
	QString & error
)
{
#if defined(VCMI_INPROCESS_REALESRGAN)
	count = std::max(1, count);
	while(realEsrganPool.size() < static_cast<size_t>(count))
		realEsrganPool.push_back(std::make_unique<RealESRGANUpscaler>());
	for(int index = 0; index < count; ++index)
	{
		if(realEsrganPool[index]->isReady())
			continue;
		appendGenerationTextLog(
			QStringLiteral("  INSTANCE-START index=%1 pool_size=%2")
				.arg(index + 1)
				.arg(realEsrganPool.size())
		);
		QElapsedTimer loadTimer;
		loadTimer.start();
		if(!realEsrganPool[index]->load(modelDirectory, error))
		{
			appendGenerationTextLog(
				QStringLiteral("  INSTANCE-FAILED index=%1 duration_ms=%2 error=%3")
					.arg(index + 1)
					.arg(loadTimer.elapsed())
					.arg(csvField(error))
			);
			return false;
		}
		if(realEsrganPool[index]->isCpu() && !realEsrganPool[index]->fallbackReason().isEmpty())
		{
			appendGenerationTextLog(
				QStringLiteral("  INSTANCE-FALLBACK index=%1 reason=%2")
					.arg(index + 1)
					.arg(csvField(realEsrganPool[index]->fallbackReason()))
			);
		}
		appendGenerationTextLog(
			QStringLiteral("  INSTANCE-READY index=%1 duration_ms=%2 backend=%3 device=%4 threads=%5")
				.arg(index + 1)
				.arg(loadTimer.elapsed())
				.arg(realEsrganPool[index]->isCpu() ? QStringLiteral("cpu") : QStringLiteral("vulkan"))
				.arg(csvField(realEsrganPool[index]->deviceName()))
				.arg(realEsrganPool[index]->threadCount())
		);
	}
	realEsrganInstanceCount = count;
	return true;
#else
	Q_UNUSED(count);
	Q_UNUSED(modelDirectory);
	error = tr("The in-process Real-ESRGAN backend is not available on this platform.");
	return false;
#endif
}

bool HighResModGenerator::isHeroPortrait(EResourceCategory category) const
{
	return category == EResourceCategory::HERO_PORTRAIT_LARGE;
}

bool HighResModGenerator::ensureFaceRestorerLoaded(QString & error)
{
	const std::lock_guard<std::mutex> lock(faceRestorerMutex);
	if(currentOptions.faceRestorationModelPath.isEmpty())
		currentOptions.faceRestorationModelPath = GFPGANFaceRestorer::findModelPath(currentOptions.backendPath);
	if(currentOptions.faceRestorationModelPath.isEmpty())
	{
		error = tr("Face restoration is enabled, but no GFPGAN ONNX model was found.");
		return false;
	}

	if(faceRestorer
		&& faceRestorer->isReady()
		&& faceRestorationLoadedDeviceValid
		&& faceRestorationLoadedDevice == currentOptions.faceRestorationDevice
		&& faceRestorer->modelPath() == QFileInfo(currentOptions.faceRestorationModelPath).absoluteFilePath())
		return true;

	faceRestorer = std::make_unique<GFPGANFaceRestorer>();
	faceRestorationLoadedDeviceValid = false;
	const GFPGANFaceRestorer::EDevice faceDevice = [&]()
	{
		switch(currentOptions.faceRestorationDevice)
		{
		case EFaceRestorationDevice::GPU:
			return GFPGANFaceRestorer::EDevice::GPU;
		case EFaceRestorationDevice::CPU:
			return GFPGANFaceRestorer::EDevice::CPU;
		case EFaceRestorationDevice::AUTO:
		default:
			return GFPGANFaceRestorer::EDevice::AUTO;
		}
	}();
	QElapsedTimer loadTimer;
	loadTimer.start();
	if(!faceRestorer->load(
		currentOptions.faceRestorationModelPath,
		faceDevice,
		error))
	{
		faceRestorer.reset();
		return false;
	}
	faceRestorationLoadedDevice = currentOptions.faceRestorationDevice;
	faceRestorationLoadedDeviceValid = true;

	const QString modelName = GFPGANFaceRestorer::modelDisplayName(currentOptions.faceRestorationModelPath);
	appendGenerationTextLog(
		QStringLiteral("  FACE-RESTORATION-READY model=%1 device=%2 provider=%3 duration_ms=%4")
			.arg(csvField(modelName))
			.arg(GFPGANFaceRestorer::deviceName(faceDevice))
			.arg(csvField(faceRestorer->executionProvider()))
			.arg(loadTimer.elapsed())
	);
	return true;
}

void HighResModGenerator::prepareMultithreading(const QString & backendPath)
{
#if defined(VCMI_INPROCESS_REALESRGAN)
	const ScopedAtomicFlag busyGuard(backgroundBusy);
	if(running)
	{
		emit multithreadingPreparationChanged(false, tr("Generation is already running."));
		return;
	}
	if(multithreadingPrepared)
	{
		emit multithreadingPreparationChanged(true, QString());
		return;
	}

	emit multithreadingPreparationChanged(false, QString());
	const QString modelDirectory = QDir(QFileInfo(backendPath).absolutePath())
		.filePath(QStringLiteral("models"));
	QString error;
	if(!ensureInferencePool(2, modelDirectory, error))
	{
		appendGenerationTextLog(
			QStringLiteral("  STARTUP multithreading status=failed error=%1")
				.arg(csvField(error))
		);
		emit multithreadingPreparationChanged(false, error);
		return;
	}

	multithreadingPrepared = true;
	appendGenerationTextLog(
		QStringLiteral("  STARTUP multithreading status=ready instances=2 backend=%1")
			.arg(realEsrganPool.front()->isCpu() ? QStringLiteral("cpu") : QStringLiteral("vulkan"))
	);
	emit multithreadingPreparationChanged(true, QString());
#else
	Q_UNUSED(backendPath);
	emit multithreadingPreparationChanged(
		false,
		tr("The in-process Real-ESRGAN backend is not available on this platform.")
	);
#endif
}
