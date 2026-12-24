/*
 * HighResEstimationTypes.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "../HighResGenerationTypes.h"

#include <QHash>
#include <QSet>
#include <QString>

#include <array>
#include <optional>
#include <vector>

namespace HighResEstimation
{
struct FileSample
{
	qint64 bytes = 0;
	qint64 timedMilliseconds = 0;
	qint64 pixels = 0;
	qint64 sourceBytes = 0;
	qint64 sourceReadNs = -1;
	qint64 decodePrepareNs = -1;
	qint64 backendNs = -1;
	qint64 maskNs = -1;
	qint64 encodeNs = -1;
	qint64 commitNs = -1;
	QString resource;
	QString category;
	QString output;
	QString kind;
	QString frameKey;
	int scale = 0;
	bool newFormat = false;
};

struct ScaleModelBucket
{
	std::vector<qint64> bytesPerOutputPixel;
	std::vector<qint64> maskNsPerPixel;
	std::vector<qint64> encodeNsPerOutputPixel;
	std::vector<qint64> commitNsPerOutputPixel;
};

struct SourceDensityModelBucket
{
	std::vector<qint64> sourceReadNsPerPixel;
	std::vector<qint64> decodePrepareNsPerPixel;
	std::array<ScaleModelBucket, 3> scales;
};

struct ModelBucket
{
	std::vector<qint64> sourceReadNsPerPixel;
	std::vector<qint64> decodePrepareNsPerPixel;
	std::vector<qint64> backendNsPerPixel;
	std::array<ScaleModelBucket, 3> scales;
	std::array<SourceDensityModelBucket, 4> sourceDensityBuckets;
};

struct ResourceProfile
{
	qint64 pixels = 0;
	int frames = 1;
	qint64 sourceBytes = 0;
	qint64 backendNs = -1;
	qint64 observedWallMs = -1;
	int groups = 0;
	int isBatched = -1; ///< -1: unknown, 0: image/single, 1: batched animation, 2: mapping
	qint64 observedBytes = -1;
};

struct PhysicalModel
{
	bool enabled = false;
	int referenceScale = 4;
	bool applyBenchmarkGpuScale = true;
	bool supportsBatchedAnimations = true;
	double referenceGpuTimeScale = 1.0;
	double batchStartupMs = 0.0;
	double mappingBatchStartupMs = -1.0;
	double zipOverheadMs = 50.0;
	double zipMsPerMb = 28.0;
	double refineStartupMs = 0.0;
	double refineImageMs = 60000.0;
	double refineFrameMs = 60000.0;
	double defaultFramesPerGroup = 10.0;
	std::array<double, 3> scaleTimeMultipliers = {1.0, 1.0, 1.0};
	std::array<double, 3> scaleBytesMultipliers = {1.0, 1.0, 1.0};
	std::array<double, 4> outputBytesPerOutputPixel = {0.35, 0.35, 0.35, 0.35};
	std::array<double, 3> imageCoef = {};
	std::array<double, 4> animSingleCoef = {};
	std::array<double, 7> animBatchedCoef = {};
	std::array<double, 3> mappingCoef = {};
};

struct PredictionModel
{
	std::array<ModelBucket, 5> imageBuckets;
	std::array<ModelBucket, 5> frameBuckets;
	QHash<QString, ResourceProfile> resourceProfiles;
	std::array<double, 3> imageSourceDensityThresholds = {};
	std::array<double, 3> frameSourceDensityThresholds = {};
	std::vector<qint64> animationDecodeNs;
	std::vector<qint64> layoutBytes;
	std::vector<qint64> layoutNs;
	double outputSizeCorrection = 1.0;
	double wallTimeCorrection = 1.0;
	PhysicalModel physicalModel;
};

struct ResourceSample
{
	QString category;
	QString loggedCategory;
	std::array<qint64, 3> bytes = {};
	std::array<qint64, 3> milliseconds = {};
	std::array<bool, 3> present = {};
	qint64 pixels = 0;
	qint64 sourceBytes = 0;
	QSet<QString> frameKeys;
	bool animation = false;
	bool hasX4Anchor = false;
};

struct Database
{
	QHash<QString, ResourceSample> byResource;
};

struct Cache
{
	QString signature;
	Database database;
	PredictionModel model;
};
}
