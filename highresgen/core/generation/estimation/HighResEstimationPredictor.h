/*
 * HighResEstimationPredictor.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "../HighResGenerationTypes.h"
#include "HighResEstimationTypes.h"

#include <cstddef>
#include <functional>
#include <vector>

namespace HighResEstimation
{
using HighResGeneration::Workload;

struct TimeScales
{
	double gpu = 1.0;
	double io = 1.0;
	double cpu = 1.0;
};

struct ResourceResolver
{
	std::function<bool(const ResourcePath &, HighResGeneration::ResourceInfo &)> inspectResource;
	std::function<HighResGeneration::EResourceCategory(const ResourcePath &)> categoryForResource;
	std::function<QString(HighResGeneration::EResourceCategory)> categoryKey;
};

class Predictor
{
public:
	Predictor(
		const Cache & cache,
		std::vector<int> scales,
		TimeScales timeScales,
		ResourceResolver resolver = {}
	);

	HighResGeneration::GenerationEstimate estimateResources(
		const std::vector<ResourcePath> & selectedResources,
		HighResGeneration::EAlgorithm algorithm,
		bool multithreaded,
		const HighResGeneration::EstimateContext & context = {}
	) const;

private:
	enum class EPhysicalRegime
	{
		IMAGE = 0,
		ANIM_SINGLE = 1,
		ANIM_BATCHED = 2,
		MAPPING = 3
	};

	HighResGeneration::GenerationEstimate estimateResourcesPhysical(
		const std::vector<ResourcePath> & selectedResources,
		HighResGeneration::EAlgorithm algorithm,
		const HighResGeneration::EstimateContext & context
	) const;
	double predictPhysicalWallMs(
		EPhysicalRegime regime,
		qint64 pixels,
		int frames,
		int groups,
		qint64 sourceBytes
	) const;
	double physicalScaleFactor() const;
	double physicalBytesScaleFactor(int scale) const;
	double physicalGpuRatio() const;
	enum class ESharedModelField
	{
		SOURCE_READ,
		DECODE_PREPARE,
		BACKEND
	};

	static qint64 median(std::vector<qint64> values);
	static qint64 nanosecondsToMicroseconds(qint64 nanoseconds);
	static Workload scaleWorkloadTime(Workload workload, qint64 targetUs);
	static int pipelineWorkerCount(bool multithreaded);
	static qint64 pipelineWallTimeUs(Workload workload, int workerCount);

	int bucketIndex(qint64 pixels) const;
	int densityBucketIndex(bool animation, qint64 pixels, qint64 sourceBytes, int frameCount) const;
	qint64 modelValue(
		bool animation,
		qint64 pixels,
		qint64 sourceBytes,
		int frameCount,
		ESharedModelField field
	) const;
	qint64 scaleModelValue(
		bool animation,
		qint64 pixels,
		qint64 sourceBytes,
		int frameCount,
		size_t scaleIndex,
		std::vector<qint64> ScaleModelBucket::*field
	) const;
	bool resourceComplete(const ResourceSample & sample) const;
	qint64 resourceBytes(const ResourceSample & sample) const;
	qint64 exactMilliseconds(const ResourceSample & sample) const;
	double hardwareTimeScale(bool animation, qint64 pixels, int frameCount, qint64 sourceBytes) const;
	Workload predictWorkload(
		bool animation,
		qint64 pixels,
		int frameCount,
		qint64 sourceBytes,
		qint64 observedBackendNs
	) const;
	Workload predictedWorkload(const ResourceSample & sample) const;

	const Cache & cache;
	std::vector<int> scales;
	std::vector<size_t> requestedScaleIndices;
	TimeScales timeScales;
	ResourceResolver resolver;
};
}
