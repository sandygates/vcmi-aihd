/*
 * HighResEstimationModel.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "HighResEstimationModel.h"

#include "../internal/HighResGenerationInternal.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <cmath>

using namespace HighResGenerationInternal;

namespace HighResEstimation
{
namespace
{
void setModelValue(const QJsonObject & source, const char * key, std::vector<qint64> & target)
{
	const qint64 value = static_cast<qint64>(source.value(key).toDouble(-1));
	target.clear();
	if(value >= 0)
		target.push_back(value);
}

bool loadScales(const QJsonObject & source, std::array<ScaleModelBucket, 3> & target)
{
	const QJsonArray scaleModels = source.value("scales").toArray();
	if(scaleModels.isEmpty())
	{
		for(ScaleModelBucket & scaleBucket : target)
		{
			setModelValue(source, "bytesPerOutputPixel", scaleBucket.bytesPerOutputPixel);
			setModelValue(source, "maskNsPerPixel", scaleBucket.maskNsPerPixel);
			setModelValue(source, "encodeNsPerOutputPixel", scaleBucket.encodeNsPerOutputPixel);
			setModelValue(source, "commitNsPerOutputPixel", scaleBucket.commitNsPerOutputPixel);
		}
		return true;
	}
	if(scaleModels.size() != 3)
		return false;
	for(int scaleIndex = 0; scaleIndex < 3; ++scaleIndex)
	{
		const QJsonObject scaleModel = scaleModels[scaleIndex].toObject();
		if(scaleModel.value("scale").toInt() != HighResGeneration::supportedScales[scaleIndex])
			return false;
		ScaleModelBucket & scaleBucket = target[scaleIndex];
		setModelValue(scaleModel, "bytesPerOutputPixel", scaleBucket.bytesPerOutputPixel);
		setModelValue(scaleModel, "maskNsPerPixel", scaleBucket.maskNsPerPixel);
		setModelValue(scaleModel, "encodeNsPerOutputPixel", scaleBucket.encodeNsPerOutputPixel);
		setModelValue(scaleModel, "commitNsPerOutputPixel", scaleBucket.commitNsPerOutputPixel);
	}
	return true;
}

bool loadBucket(const QJsonObject & object, ModelBucket & bucket)
{
	setModelValue(object, "sourceReadNsPerPixel", bucket.sourceReadNsPerPixel);
	setModelValue(object, "decodePrepareNsPerPixel", bucket.decodePrepareNsPerPixel);
	setModelValue(object, "backendNsPerPixel", bucket.backendNsPerPixel);
	if(!loadScales(object, bucket.scales))
		return false;

	const QJsonArray densityModels = object.value("sourceDensityBuckets").toArray();
	if(densityModels.isEmpty())
		return true;
	if(densityModels.size() != 4)
		return false;
	for(int densityIndex = 0; densityIndex < 4; ++densityIndex)
	{
		const QJsonObject densityModel = densityModels[densityIndex].toObject();
		SourceDensityModelBucket & densityBucket = bucket.sourceDensityBuckets[densityIndex];
		setModelValue(densityModel, "sourceReadNsPerPixel", densityBucket.sourceReadNsPerPixel);
		setModelValue(densityModel, "decodePrepareNsPerPixel", densityBucket.decodePrepareNsPerPixel);
		if(!loadScales(densityModel, densityBucket.scales))
			return false;
	}
	return true;
}
}

std::optional<PredictionModel> loadEstimationModel(
	const QString & modelPath,
	HighResGeneration::EAlgorithm algorithm
)
{
	QFile file(modelPath);
	if(!file.open(QIODevice::ReadOnly))
		return std::nullopt;
	const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
	const int version = root.value("version").toInt();
	if((version != 1 && version != 2 && version != 3 && version != 4 && version != 5)
		|| root.value("algorithm").toString() != algorithmKey(algorithm))
	{
		return std::nullopt;
	}

	const QJsonArray image = root.value("imageBuckets").toArray();
	const QJsonArray frames = root.value("frameBuckets").toArray();
	if(image.size() != 5 || frames.size() != 5)
		return std::nullopt;

	PredictionModel loaded;
	for(int index = 0; index < 5; ++index)
	{
		if(!loadBucket(image[index].toObject(), loaded.imageBuckets[index])
			|| !loadBucket(frames[index].toObject(), loaded.frameBuckets[index]))
		{
			return std::nullopt;
		}
	}
	const auto setSample = [](const QJsonValue & value, std::vector<qint64> & target)
	{
		target.clear();
		const qint64 sample = static_cast<qint64>(value.toDouble(-1));
		if(sample >= 0)
			target.push_back(sample);
	};
	setSample(root.value("animationDecodeNs"), loaded.animationDecodeNs);
	setSample(root.value("layoutBytes"), loaded.layoutBytes);
	setSample(root.value("layoutNs"), loaded.layoutNs);
	const QJsonObject densityThresholds = root.value("sourceDensityThresholds").toObject();
	const auto loadThresholds = [](const QJsonArray & values, std::array<double, 3> & target)
	{
		if(values.size() != 3)
			return false;
		for(int index = 0; index < 3; ++index)
		{
			target[index] = values[index].toDouble(-1);
			if(target[index] < 0)
				return false;
		}
		return true;
	};
	if(version >= 3
		&& (!loadThresholds(densityThresholds.value("image").toArray(), loaded.imageSourceDensityThresholds)
			|| !loadThresholds(densityThresholds.value("animation").toArray(), loaded.frameSourceDensityThresholds)))
	{
		return std::nullopt;
	}
	if(version >= 5)
	{
		const QJsonObject corrections = root.value("predictionCorrections").toObject();
		loaded.outputSizeCorrection = corrections.value("outputSize").toDouble(1.0);
		loaded.wallTimeCorrection = corrections.value("wallTime").toDouble(1.0);
		const auto validCorrection = [](double value)
		{
			return std::isfinite(value) && value >= 0.1 && value <= 10.0;
		};
		if(!validCorrection(loaded.outputSizeCorrection)
			|| !validCorrection(loaded.wallTimeCorrection))
		{
			return std::nullopt;
		}
	}
	const QJsonObject profiles = root.value("resourceProfiles").toObject();
	for(auto it = profiles.begin(); it != profiles.end(); ++it)
	{
		const QJsonArray profile = it.value().toArray();
		if(profile.size() < 2)
			continue;
		const qint64 pixels = static_cast<qint64>(profile[0].toDouble());
		const int frames = profile[1].toInt();
		const qint64 sourceBytes = profile.size() >= 3 ? static_cast<qint64>(profile[2].toDouble()) : 0;
		const qint64 backendNs = profile.size() >= 4 ? static_cast<qint64>(profile[3].toDouble(-1)) : -1;
		if(pixels > 0 && frames > 0)
			loaded.resourceProfiles.insert(it.key(), {pixels, frames, sourceBytes, backendNs});
	}
	return loaded;
}
}
