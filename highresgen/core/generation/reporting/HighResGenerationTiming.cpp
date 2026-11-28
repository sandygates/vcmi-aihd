/*
 * HighResGenerationTiming.cpp, part of VCMI engine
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

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <algorithm>

using namespace HighResGenerationInternal;

namespace
{
QString timingStatsPath()
{
	return QDir(pathToQString(VCMIDirs::get().userCachePath() / "hd-mod-generation")).filePath("timing-stats.json");
}
}
void HighResModGenerator::loadTimingStats()
{
	timingStats.clear();
	QFile file(timingStatsPath());
	if(!file.open(QIODevice::ReadOnly))
		return;

	const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
	const int version = document.object().value("version").toInt();
	if(!document.isObject() || (version != 1 && version != 2))
	{
		logGlobal->warn("HD mod generation: ignoring unsupported timing statistics file");
		return;
	}

	const QJsonObject buckets = document.object().value("buckets").toObject();
	for(auto it = buckets.begin(); it != buckets.end(); ++it)
	{
		const QJsonObject entry = it.value().toObject();
		const auto toInt64 = [&entry](const char * key)
		{
			return static_cast<qint64>(entry.value(key).toDouble());
		};
		TimingStats stats;
		stats.items = toInt64("items");
		stats.pixels = toInt64("pixels");
		stats.prepareMs = toInt64("prepareMs");
		stats.sourceReadMs = toInt64("sourceReadMs");
		stats.sourceDecodeMs = toInt64("sourceDecodeMs");
		stats.prepareCpuMs = toInt64("prepareCpuMs");
		stats.inputWriteMs = toInt64("inputWriteMs");
		stats.backendMs = toInt64("backendMs");
		stats.backendReadMs = toInt64("backendReadMs");
		stats.finalizeMs = toInt64("finalizeMs");
		stats.resizeMs = toInt64("resizeMs");
		stats.maskMs = toInt64("maskMs");
		stats.encodeMs = toInt64("encodeMs");
		stats.commitMs = toInt64("commitMs");
		if(stats.items > 0)
			timingStats[it.key()] = stats;
	}
}

void HighResModGenerator::saveTimingStats() const
{
	QJsonObject buckets;
	for(auto it = timingStats.begin(); it != timingStats.end(); ++it)
	{
		const TimingStats & stats = it.value();
		QJsonObject entry;
		entry["items"] = stats.items;
		entry["pixels"] = stats.pixels;
		entry["prepareMs"] = stats.prepareMs;
		entry["sourceReadMs"] = stats.sourceReadMs;
		entry["sourceDecodeMs"] = stats.sourceDecodeMs;
		entry["prepareCpuMs"] = stats.prepareCpuMs;
		entry["inputWriteMs"] = stats.inputWriteMs;
		entry["backendMs"] = stats.backendMs;
		entry["backendReadMs"] = stats.backendReadMs;
		entry["finalizeMs"] = stats.finalizeMs;
		entry["resizeMs"] = stats.resizeMs;
		entry["maskMs"] = stats.maskMs;
		entry["encodeMs"] = stats.encodeMs;
		entry["commitMs"] = stats.commitMs;
		buckets[it.key()] = entry;
	}

	QJsonObject root;
	root["version"] = 2;
	root["buckets"] = buckets;

	const QString path = timingStatsPath();
	if(!QDir().mkpath(QFileInfo(path).absolutePath()))
		return;

	QSaveFile file(path);
	if(!file.open(QIODevice::WriteOnly))
		return;
	file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
	if(!file.commit())
	{
		logGlobal->warn("HD mod generation: failed to save timing statistics to %s", path.toStdString());
		return;
	}
	logGlobal->info("HD mod generation: timing statistics saved to %s", path.toStdString());
}

void HighResModGenerator::recordTimingStats()
{
	for(const PreparedImage & item : preparedImages)
	{
		for(size_t index = 0; index < selectedScales.size(); ++index)
		{
			const QString key = timingKey(currentOptions.algorithm, selectedScales[index], item.category, item.pixelCount);
			TimingStats & stats = timingStats[key];
			stats.items += 1;
			stats.pixels += item.pixelCount;
			const qint64 scaleCount = static_cast<qint64>(selectedScales.size());
			const qint64 nsPerMs = 1000000;
			stats.prepareMs += item.prepareNs / scaleCount / nsPerMs;
			stats.sourceReadMs += item.sourceReadNs / scaleCount / nsPerMs;
			stats.sourceDecodeMs += item.sourceDecodeNs / scaleCount / nsPerMs;
			stats.prepareCpuMs += item.prepareCpuNs / scaleCount / nsPerMs;
			stats.inputWriteMs += item.inputWriteNs / scaleCount / nsPerMs;
			stats.backendMs += std::max<qint64>(0, item.backendX4Ns) / scaleCount / nsPerMs;
			stats.backendReadMs += item.backendReadNs / scaleCount / nsPerMs;
			stats.finalizeMs += item.finalizeNs[index] / nsPerMs;
			stats.resizeMs += item.scaleMaskNs[index] / nsPerMs;
			stats.encodeMs += item.encodeNs[index] / nsPerMs;
			stats.commitMs += item.commitNs[index] / nsPerMs;
		}
	}
}
