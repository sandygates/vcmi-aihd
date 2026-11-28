/*
 * HighResGenerationReporting.cpp, part of VCMI engine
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

#include "../../../../lib/VCMIDirs.h"
#include "../../../../lib/logging/CLogger.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <algorithm>
#include <mutex>

using namespace HighResGenerationInternal;

namespace
{
QByteArray generationCsvHeader()
{
	return
		"no,timestamp,resource,kind,frame_group,frame_index,content_hash,width,height,scale,status,"
		"source_bytes,output,output_bytes,source_read_us,decode_prepare_us,backend_x4_us,scale_mask_us,"
		"encode_us,commit_us,total_us\n";
}
}

void HighResModGenerator::beginSession(const QString & logPath, const QString & csvPath)
{
	activeLogPath = logPath;
	activeCsvPath = csvPath;
	loggedOutputs.clear();
	generationRowNumber = 0;

	if(!activeLogPath.isEmpty() && QDir().mkpath(QFileInfo(activeLogPath).absolutePath()))
	{
		QFile file(activeLogPath);
		if(file.open(QIODevice::WriteOnly | QIODevice::Truncate))
			file.close();
	}
}

void HighResModGenerator::logSessionInfo(const QString & message)
{
	appendGenerationTextLog(QStringLiteral("  STARTUP %1").arg(message));
}

void HighResModGenerator::loadGenerationLog()
{
	loggedOutputs.clear();
	QFile file(activeCsvPath);
	if(!file.open(QIODevice::ReadOnly))
		return;

	const QStringList lines = QString::fromUtf8(file.readAll()).split('\n', Qt::SkipEmptyParts);
	const auto unquote = [](QString value)
	{
		if(value.size() >= 2 && value.startsWith('"') && value.endsWith('"'))
		{
			value = value.mid(1, value.size() - 2);
			value.replace(QStringLiteral("\"\""), QStringLiteral("\""));
		}
		return value;
	};

	if(lines.empty())
		return;
	const QStringList header = lines.front().split(',');
	const int eventColumn = header.indexOf(QStringLiteral("event"));
	const int scaleColumn = header.indexOf(QStringLiteral("scale"));
	const int outputColumn = header.indexOf(QStringLiteral("output"));
	if(scaleColumn < 0 || outputColumn < 0)
		return;

	for(int lineIndex = 1; lineIndex < lines.size(); ++lineIndex)
	{
		const QStringList fields = lines[lineIndex].split(',');
		if(fields.size() <= std::max(scaleColumn, outputColumn))
			continue;
		if(eventColumn >= 0 && (fields.size() <= eventColumn || unquote(fields[eventColumn]) != QStringLiteral("file")))
			continue;
		loggedOutputs.insert(unquote(fields[scaleColumn]) + '|' + unquote(fields[outputColumn]));
	}
}

void HighResModGenerator::appendGenerationLog(const QStringList & fields)
{
	const QString path = activeCsvPath;
	if(path.isEmpty())
		return;
	QFile file(path);
	const bool writeHeader = !file.exists() || file.size() == 0;
	if(!file.open(QIODevice::WriteOnly | QIODevice::Append))
		return;

	if(writeHeader)
		file.write(generationCsvHeader());

	QStringList values = {
		QString::number(++generationRowNumber),
		QDateTime::currentDateTime().toString(Qt::ISODateWithMs)
	};
	values += fields;
	QByteArray row;
	for(const QString & value : values)
		row += csvField(value).toUtf8() + ',';
	row[row.size() - 1] = '\n';
	file.write(row);
	file.flush();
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

void HighResModGenerator::beginLoggedOperation(const QString & operation)
{
	appendGenerationTextLog(QStringLiteral("BEGIN %1").arg(operation));
}

void HighResModGenerator::endLoggedOperation(const QString & operation, qint64 durationMs, const QString & status)
{
	QString line = QStringLiteral("  END %1 duration_ms=%2").arg(operation).arg(durationMs);
	if(!status.isEmpty())
		line += QStringLiteral(" status=%1").arg(status);
	appendGenerationTextLog(line);
}

namespace
{
qint64 directorySizeBytes(const QString & path)
{
	qint64 result = 0;
	QDirIterator iterator(path, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
	while(iterator.hasNext())
	{
		iterator.next();
		result += QFileInfo(iterator.filePath()).size();
	}
	return result;
}

QString sourceBytesForRow(bool animation, qint64 sourceBytes)
{
	return animation ? QStringLiteral("0") : QString::number(sourceBytes);
}
}

void HighResModGenerator::logGenerationSummary(const QString & status)
{
	appendGenerationTextLog(
		QStringLiteral(
			"  SUMMARY status=%1 processed_images=%2 generated_images=%3 skipped_images=%4 resources=%5 animations=%6 failed_inputs=%7 duration_ms=%8 output_bytes=%9"
		)
			.arg(status)
			.arg(generatedImageCount + skippedImageCount)
			.arg(generatedImageCount)
			.arg(skippedImageCount)
			.arg(resources.size())
			.arg(animations.size())
			.arg(failedInputCount)
			.arg(overallTimer.isValid() ? overallTimer.elapsed() : 0)
			.arg(directorySizeBytes(finalModDir))
	);
}

namespace
{
qint64 nonNegativeSum(std::initializer_list<qint64> values)
{
	qint64 result = 0;
	for(qint64 value : values)
		if(value > 0)
			result += value;
	return result;
}

QString durationMicroseconds(qint64 nanoseconds)
{
	if(nanoseconds < 0)
		return QStringLiteral("-1");
	return QString::number((nanoseconds + 500) / 1000);
}

}

void HighResModGenerator::logReusedOutput(
	const PreparedImage & prepared,
	int scale,
	const QString & relativePath
)
{
	const QString destination = QDir(finalModDir).filePath("content/" + relativePath);
	if(relativePath.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive))
		++skippedImageCount;
	QSize sourceSize = prepared.sourceSize;
	if(!sourceSize.isValid())
	{
		QImageReader reader(destination);
		const QSize outputSize = reader.size();
		if(outputSize.isValid())
			sourceSize = QSize(std::max(1, outputSize.width() / scale), std::max(1, outputSize.height() / scale));
	}
	const bool animation = prepared.type == PreparedImage::EType::ANIMATION_FRAME;
	appendGenerationLog(
		{QString::fromStdString(animation ? prepared.animation.getName() : prepared.resource.getName()),
		 animation ? QStringLiteral("animation_frame") : QStringLiteral("image"),
		 animation ? QString::number(prepared.group) : QString(),
		 animation ? QString::number(prepared.frame) : QString(),
		 prepared.contentHash,
		 QString::number(sourceSize.width()),
		 QString::number(sourceSize.height()),
		 QString::number(scale),
		 QStringLiteral("reused"),
		 sourceBytesForRow(animation, prepared.sourceBytes),
		 relativePath,
		 QString::number(QFileInfo(destination).size()),
		 QStringLiteral("0"),
		 QStringLiteral("0"),
		 QStringLiteral("0"),
		 QStringLiteral("0"),
		 QStringLiteral("0"),
		 QStringLiteral("0"),
		 QStringLiteral("0")}
	);
}

void HighResModGenerator::logAnimationDecode(const PreparedAnimation & animation)
{
	appendGenerationLog(
		{QString::fromStdString(animation.resource.getName()),
		 QStringLiteral("animation_decode"),
		 {},
		 {},
		 {},
		 QStringLiteral("0"),
		 QStringLiteral("0"),
		 QStringLiteral("0"),
		 QStringLiteral("generated"),
		 QString::number(animation.sourceBytes),
		 {},
		 QStringLiteral("0"),
		 durationMicroseconds(animation.sourceReadNs),
		 durationMicroseconds(animation.sourceDecodeNs),
		 QStringLiteral("0"),
		 QStringLiteral("0"),
		 QStringLiteral("0"),
		 QStringLiteral("0"),
		 durationMicroseconds(nonNegativeSum({animation.sourceReadNs, animation.sourceDecodeNs}))}
	);
}

void HighResModGenerator::logAnimationDecodeOnce(const PreparedAnimation & animation)
{
	const QString animationKey = QString::fromStdString(animation.resource.getName());
	if(loggedAnimationDecodes.contains(animationKey))
		return;
	logAnimationDecode(animation);
	loggedAnimationDecodes.insert(animationKey);
}

void HighResModGenerator::logX4Result(const PreparedImage & prepared, const FinalizeScaleResult * x4Output)
{
	const bool animation = prepared.type == PreparedImage::EType::ANIMATION_FRAME;
	const bool reused = prepared.backendX4Ns < 0;
	const bool hasOutput = x4Output && !x4Output->ignored && !x4Output->failed;
	if(!hasOutput)
		return;

	if(hasOutput && !x4Output->skipped)
		++generatedImageCount;
	else if(hasOutput && x4Output->skipped)
		++skippedImageCount;
	const QString relativePath = hasOutput ? x4Output->relativePath : QString();
	const QString destination = relativePath.isEmpty() ? QString() : QDir(finalModDir).filePath("content/" + relativePath);
	qint64 scaleMaskNs = 0;
	qint64 encodeNs = 0;
	qint64 commitNs = 0;
	if(hasOutput && !x4Output->skipped)
	{
		scaleMaskNs = x4Output->scaleMaskNs;
		encodeNs = x4Output->encodeNs;
		commitNs = x4Output->commitNs;
	}
	const qint64 sourceReadNs = animation ? -1 : prepared.sourceReadNs;
	const qint64 decodePrepareNs = animation
		? prepared.prepareCpuNs + prepared.inputWriteNs
		: prepared.sourceDecodeNs + prepared.prepareCpuNs + prepared.inputWriteNs;
	if(!x4Output->skipped)
	{
		calibrateTimeScales(
			animation,
			prepared.pixelCount,
			4,
			sourceReadNs,
			decodePrepareNs,
			prepared.backendX4Ns,
			scaleMaskNs,
			encodeNs,
			commitNs
		);
	}
	appendGenerationLog(
		{QString::fromStdString(animation ? prepared.animation.getName() : prepared.resource.getName()),
		 animation ? QStringLiteral("animation_frame") : QStringLiteral("image"),
		 animation ? QString::number(prepared.group) : QString(),
		 animation ? QString::number(prepared.frame) : QString(),
		 prepared.contentHash,
		 QString::number(prepared.sourceSize.width()),
		 QString::number(prepared.sourceSize.height()),
		 QStringLiteral("4"),
		 reused ? QStringLiteral("reused") : QStringLiteral("generated"),
		 sourceBytesForRow(animation, prepared.sourceBytes),
		 relativePath,
		 destination.isEmpty() ? QStringLiteral("0") : QString::number(QFileInfo(destination).size()),
		 durationMicroseconds(sourceReadNs),
		 durationMicroseconds(decodePrepareNs),
		 durationMicroseconds(prepared.backendX4Ns),
		 durationMicroseconds(scaleMaskNs),
		 durationMicroseconds(encodeNs),
		 durationMicroseconds(commitNs),
		 durationMicroseconds(nonNegativeSum(
			 {sourceReadNs, decodePrepareNs, prepared.backendX4Ns, scaleMaskNs, encodeNs, commitNs}
		 ))}
	);
}

void HighResModGenerator::logScaleResult(const PreparedImage & prepared, const FinalizeScaleResult & result)
{
	const bool animation = prepared.type == PreparedImage::EType::ANIMATION_FRAME;
	++generatedImageCount;
	const QString destination = QDir(finalModDir).filePath("content/" + result.relativePath);
	const bool firstOutputScale = !selectedScales.empty() && result.scale == selectedScales.front();
	const bool includesX4Output = !selectedScales.empty() && selectedScales.front() == 4;
	const bool includesSharedWork = firstOutputScale && !includesX4Output;
	const qint64 sourceReadNs = includesSharedWork ? (animation ? -1 : prepared.sourceReadNs) : -1;
	const qint64 decodePrepareNs = includesSharedWork
		? (animation
			? prepared.prepareCpuNs + prepared.inputWriteNs
			: prepared.sourceDecodeNs + prepared.prepareCpuNs + prepared.inputWriteNs)
		: -1;
	const qint64 backendNs = includesSharedWork || currentOptions.algorithm != EAlgorithm::REALESRGAN
		? prepared.backendX4Ns
		: -1;
	if(includesSharedWork)
	{
		calibrateTimeScales(
			animation,
			prepared.pixelCount,
			result.scale,
			sourceReadNs,
			decodePrepareNs,
			backendNs,
			result.scaleMaskNs,
			result.encodeNs,
			result.commitNs
		);
	}
	appendGenerationLog(
		{QString::fromStdString(animation ? prepared.animation.getName() : prepared.resource.getName()),
		 animation ? QStringLiteral("animation_frame") : QStringLiteral("image"),
		 animation ? QString::number(prepared.group) : QString(),
		 animation ? QString::number(prepared.frame) : QString(),
		 prepared.contentHash,
		 QString::number(prepared.sourceSize.width()),
		 QString::number(prepared.sourceSize.height()),
		 QString::number(result.scale),
		 QStringLiteral("generated"),
		 sourceBytesForRow(animation, prepared.sourceBytes),
		 result.relativePath,
		 QString::number(QFileInfo(destination).size()),
		 durationMicroseconds(sourceReadNs),
		 durationMicroseconds(decodePrepareNs),
		 durationMicroseconds(backendNs),
		 durationMicroseconds(result.scaleMaskNs),
		 durationMicroseconds(result.encodeNs),
		 durationMicroseconds(result.commitNs),
		 durationMicroseconds(nonNegativeSum(
			 {sourceReadNs, decodePrepareNs, backendNs, result.scaleMaskNs, result.encodeNs, result.commitNs}
		 ))}
	);
}

void HighResModGenerator::logAnimationLayout(
	const PreparedAnimation & animation,
	int scale,
	const QString & relativePath,
	qint64 encodeNs,
	qint64 commitNs,
	bool reused
)
{
	const QString destination = QDir(finalModDir).filePath("content/" + relativePath);
	appendGenerationLog(
		{QString::fromStdString(animation.resource.getName()),
		 QStringLiteral("animation_layout"),
		 {},
		 {},
		 {},
		 QStringLiteral("0"),
		 QStringLiteral("0"),
		 QString::number(scale),
		 reused ? QStringLiteral("reused") : QStringLiteral("generated"),
		 QStringLiteral("0"),
		 relativePath,
		 QString::number(QFileInfo(destination).size()),
		 QStringLiteral("0"),
		 QStringLiteral("0"),
		 QStringLiteral("0"),
		 QStringLiteral("0"),
		 durationMicroseconds(encodeNs),
		 durationMicroseconds(commitNs),
		 durationMicroseconds(nonNegativeSum({encodeNs, commitNs}))}
	);
}
