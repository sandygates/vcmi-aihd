/*
 * HighResEstimationPredictorTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "../../highresgen/core/generation/estimation/HighResEstimationPredictor.h"

#include <gtest/gtest.h>

using namespace HighResEstimation;
using HighResGeneration::EAlgorithm;
using HighResGeneration::GenerationEstimate;
using HighResGeneration::Workload;

namespace
{
void setModelValues(ModelBucket & bucket)
{
	bucket.sourceReadNsPerPixel = {1};
	bucket.decodePrepareNsPerPixel = {1};
	bucket.backendNsPerPixel = {1};
	for(ScaleModelBucket & scale : bucket.scales)
	{
		scale.bytesPerOutputPixel = {1000000};
		scale.maskNsPerPixel = {1};
		scale.encodeNsPerOutputPixel = {1000000};
		scale.commitNsPerOutputPixel = {1000000};
	}
}

Cache exactImageCache()
{
	Cache cache;
	for(ModelBucket & bucket : cache.model.imageBuckets)
		setModelValues(bucket);

	ResourceSample sample;
	sample.category = QStringLiteral("test");
	for(size_t index = 0; index < sample.bytes.size(); ++index)
	{
		sample.bytes[index] = 1000;
		sample.milliseconds[index] = static_cast<qint64>(10 * (index + 1));
		sample.present[index] = true;
	}
	sample.pixels = 64 * 64;
	sample.sourceBytes = 4096;
	cache.database.byResource.insert(QStringLiteral("DATA/TEST"), sample);
	return cache;
}
}

TEST(HighResEstimationPredictorTest, UsesRecordedScaleTotalsForCompleteResources)
{
	const Cache cache = exactImageCache();
	const ResourcePath resource("DATA/TEST", EResType::IMAGE);
	const Predictor predictor(cache, {2, 3, 4}, {1.0, 1.0, 1.0});

	const GenerationEstimate estimate =
		predictor.estimateResources({resource}, EAlgorithm::REALESRGAN, false);

	EXPECT_EQ(estimate.selectedResources, 1);
	EXPECT_EQ(estimate.exactResources, 1);
	EXPECT_EQ(estimate.fallbackResources, 0);
	EXPECT_EQ(estimate.estimatedBytes, 3000);
	EXPECT_EQ(estimate.totalWorkload.totalUs(), 60000);
	EXPECT_EQ(estimate.totalWorkload.bytes, 3000);
	ASSERT_EQ(estimate.resourceWorkloads.count(resource), 1);
	EXPECT_EQ(estimate.resourceWorkloads.at(resource).totalUs(), 60000);
}

TEST(HighResEstimationPredictorTest, UsesDefaultWorkloadWhenAResourceHasNoSamples)
{
	Cache cache;
	for(ModelBucket & bucket : cache.model.imageBuckets)
		setModelValues(bucket);

	const ResourcePath resource("DATA/UNKNOWN", EResType::IMAGE);
	const Predictor predictor(cache, {2}, {1.0, 1.0, 1.0});
	const GenerationEstimate estimate =
		predictor.estimateResources({resource}, EAlgorithm::REALESRGAN, false);

	EXPECT_EQ(estimate.selectedResources, 1);
	EXPECT_EQ(estimate.fallbackResources, 1);
	EXPECT_EQ(estimate.defaultResources, 1);
	EXPECT_GT(estimate.totalWorkload.totalUs(), 0);
	ASSERT_EQ(estimate.resourceWorkloads.count(resource), 1);
}

TEST(HighResEstimationPredictorTest, AppliesModelCorrectionsToFinalEstimate)
{
	Cache cache = exactImageCache();
	const ResourcePath resource("DATA/TEST", EResType::IMAGE);
	const Predictor baseline(cache, {2, 3, 4}, {1.0, 1.0, 1.0});
	const GenerationEstimate baselineEstimate =
		baseline.estimateResources({resource}, EAlgorithm::REALESRGAN, false);

	cache.model.outputSizeCorrection = 1.5;
	cache.model.wallTimeCorrection = 2.0;
	const Predictor corrected(cache, {2, 3, 4}, {1.0, 1.0, 1.0});
	const GenerationEstimate correctedEstimate =
		corrected.estimateResources({resource}, EAlgorithm::REALESRGAN, false);

	EXPECT_EQ(
		correctedEstimate.estimatedBytes,
		static_cast<qint64>(baselineEstimate.estimatedBytes * 1.5)
	);
	EXPECT_NEAR(
		correctedEstimate.estimatedMs,
		baselineEstimate.estimatedMs * 2.0,
		1.0
	);
	EXPECT_EQ(
		correctedEstimate.totalWorkload.totalUs(),
		baselineEstimate.totalWorkload.totalUs()
	);
}
