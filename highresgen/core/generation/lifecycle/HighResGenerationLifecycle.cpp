/*
 * HighResGenerationLifecycle.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "../internal/HighResGenerationCommon.h"

#include <QElapsedTimer>

#include <mutex>

using namespace HighResGenerationInternal;

std::atomic<double> HighResModGenerator::gpuTimeScale{1.0};
std::atomic<double> HighResModGenerator::ioTimeScale{1.0};
std::atomic<double> HighResModGenerator::cpuTimeScale{1.0};

HighResModGenerator::HighResModGenerator(QObject * parent)
	: QObject(parent)
{
#if defined(VCMI_INPROCESS_REALESRGAN)
	realEsrganPool.push_back(std::make_unique<RealESRGANUpscaler>());
#endif
}

bool HighResModGenerator::isBusy() const
{
	return backgroundBusy.load();
}

void HighResModGenerator::requestShutdown()
{
	cancelRequested = true;
}

void HighResModGenerator::beginSession(const QString & logPath, const QString & csvPath)
{
	Q_UNUSED(csvPath);
	activeLogPath = logPath;
	if(!activeLogPath.isEmpty() && QDir().mkpath(QFileInfo(activeLogPath).absolutePath()))
	{
		QFile file(activeLogPath);
		if(file.open(QIODevice::WriteOnly | QIODevice::Append))
			file.close();
	}
}

void HighResModGenerator::logSessionInfo(const QString & message)
{
	appendGenerationTextLog(QStringLiteral("  STARTUP %1").arg(message));
}

void HighResModGenerator::appendGenerationTextLog(const QString & line)
{
	if(activeLogPath.isEmpty())
		return;

	static std::mutex logMutex;
	const std::lock_guard lock(logMutex);

	QFile file(activeLogPath);
	if(!file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
	{
		logGlobal->warn("HD mod generation: failed to write text log in %s", activeLogPath.toStdString());
		return;
	}

	const QString timestamp = QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
	file.write(QStringLiteral("%1 %2\n").arg(timestamp, line).toUtf8());
	file.flush();
}

bool HighResModGenerator::decodeImage(const QByteArray & data, QImage & image)
{
	if(isH3Pcx(data))
	{
		image = decodeH3Pcx(data);
		return !image.isNull();
	}

	image = QImage::fromData(data);
	if(image.isNull())
		return false;

	image = image.convertToFormat(QImage::Format_RGBA8888);
	return !image.isNull();
}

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
	return true;
#else
	Q_UNUSED(count);
	Q_UNUSED(modelDirectory);
	error = tr("The in-process Real-ESRGAN backend is not available on this platform.");
	return false;
#endif
}
