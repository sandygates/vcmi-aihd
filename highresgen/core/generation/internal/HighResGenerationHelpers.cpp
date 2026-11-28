/*
 * HighResGenerationHelpers.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "HighResGenerationInternal.h"
#include "../../../../lib/json/JsonNode.h"
#include "../../../../lib/VCMIDirs.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QThread>

#include <algorithm>

namespace HighResGenerationInternal
{
double speedFromTimeScale(double timeScale)
{
	return 1.0 / std::clamp(timeScale, 0.1, 10.0);
}

QString scaleListLabel(const std::vector<int> & scales)
{
	QStringList values;
	for(int scale : scales)
		values.push_back(QStringLiteral("x%1").arg(scale));
	return values.join(QStringLiteral(", "));
}

QString finalizeOperationName(const std::vector<int> & scales)
{
	QStringList values;
	for(int scale : scales)
		values.push_back(QStringLiteral("x%1").arg(scale));
	return QStringLiteral("finalize-") + values.join('-');
}

std::optional<int> indexedEntity(const JsonNode & node)
{
	const JsonNode & index = node["index"];
	if(index.isNull())
		return std::nullopt;
	return static_cast<int>(index.Integer());
}

int pipelineWorkerCount(bool multithreaded)
{
	const int idealThreadCount = std::max(1, QThread::idealThreadCount());
	return multithreaded
		? std::clamp(idealThreadCount / 2, 2, 8)
		: std::min(4, idealThreadCount);
}

qint64 pipelineWallTimeUs(const HighResGeneration::Workload & workload, int workerCount)
{
	const qint64 workers = std::max(1, workerCount);
	const qint64 cpuAndIoUs = workload.cpuUs + workload.ioUs;
	const qint64 parallelCpuUs = (cpuAndIoUs + workers - 1) / workers;
	return std::max(workload.gpuUs, parallelCpuUs);
}

QString estimationModelPath(const QString & algorithm)
{
	const QString fileName = QStringLiteral("estimation-model-%1.json").arg(algorithm);
	QStringList configDirectories = {QDir(QCoreApplication::applicationDirPath()).filePath("config")};
	for(const auto & dataPath : VCMIDirs::get().dataPaths())
		configDirectories.push_back(pathToQString(dataPath / "config"));
	configDirectories.removeDuplicates();
	for(const QString & configDirectory : configDirectories)
	{
		const QString path = QDir(configDirectory).filePath(fileName);
		if(QFileInfo(path).isFile())
			return QDir::cleanPath(path);
	}
	return {};
}

qint64 medianDuration(std::vector<qint64> values)
{
	if(values.empty())
		return -1;
	std::sort(values.begin(), values.end());
	const size_t middle = values.size() / 2;
	if(values.size() % 2 == 1)
		return values[middle];
	return values[middle - 1] / 2 + values[middle] / 2
		+ (values[middle - 1] % 2 + values[middle] % 2) / 2;
}

bool imagesMatchWithinTolerance(const QImage & lhs, const QImage & rhs)
{
	if(lhs.size() != rhs.size() || lhs.format() != rhs.format())
		return false;
	const int bytesPerPixel = lhs.depth() / 8;
	if(bytesPerPixel < 3)
		return false;
	for(int y = 0; y < lhs.height(); ++y)
	{
		const uchar * left = lhs.constScanLine(y);
		const uchar * right = rhs.constScanLine(y);
		for(int x = 0; x < lhs.width(); ++x)
		{
			for(int channel = 0; channel < 3; ++channel)
			{
				const int offset = x * bytesPerPixel + channel;
				if(std::abs(static_cast<int>(left[offset]) - static_cast<int>(right[offset])) > 1)
					return false;
			}
		}
	}
	return true;
}

QByteArray frameContentHash(const QImage & image)
{
	const QImage source = image.convertToFormat(QImage::Format_RGBA8888);
	if(source.isNull())
		return {};
	return QCryptographicHash::hash(
		QByteArray(
			reinterpret_cast<const char *>(source.constBits()),
			static_cast<int>(source.sizeInBytes())
		),
		QCryptographicHash::Sha256
	);
}
}
