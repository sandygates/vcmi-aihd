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

TEST(HighResEstimationPredictorTest, PhysicalModelRespectsNonBatchedAlgorithmAndObservedBytes)
{
	Cache cache;
	auto & pm = cache.model.physicalModel;
	pm.enabled = true;
	pm.referenceScale = 4;
	pm.applyBenchmarkGpuScale = false;
	pm.supportsBatchedAnimations = false;
	pm.scaleTimeMultipliers = {0.5, 0.75, 1.0};
	pm.scaleBytesMultipliers = {1.25, 1.06, 1.0};
	pm.outputBytesPerOutputPixel = {1.0, 0.1, 0.9, 0.5};
	pm.animSingleCoef = {10.0, 5.0, 100.0, 0.0};
	pm.animBatchedCoef = {5000.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
	pm.refineStartupMs = 40000.0;
	pm.refineImageMs = 40000.0;
	pm.refineFrameMs = 20000.0;

	const ResourcePath anim("SPRITES/CRBAT", EResType::ANIMATION);
	cache.model.resourceProfiles.insert(
		QStringLiteral("SPRITES/CRBAT|2"),
		{10000, 10, 50000, -1, 1200, 1, 0, 160000}
	);

	std::map<ResourcePath, bool> resourceAnimations = {{anim, true}};
	HighResGeneration::EstimateContext context;
	context.resourceAnimations = &resourceAnimations;
	context.refineImageCount = 1;
	context.refineFrameCount = 2;

	const Predictor predictor(cache, {2}, {1.0, 1.0, 1.0});
	const GenerationEstimate estimate =
		predictor.estimateResources({anim}, EAlgorithm::REALESRGAN, false, context);

	EXPECT_EQ(estimate.exactResources, 1);
	EXPECT_EQ(estimate.fallbackResources, 0);
	// Observed x4 bytes = 160000 -> x2 pixel ratio 0.25 * scaleBytesMultiplier 1.25 = 50000
	EXPECT_EQ(estimate.estimatedBytes, 50000);
	// Resource wall time: 1200 * 0.5 = 600ms; refine: 40000 + 40000 + 2*20000 = 120000ms
	EXPECT_NEAR(estimate.estimatedMs, 600.0 + 120000.0 + (50000.0 / (1024.0 * 1024.0)) * pm.zipMsPerMb, 2.0);
}

TEST(HighResEstimationPredictorTest, PhysicalModelMatchesMappingProfilesOnlyForMappings)
{
	Cache cache;
	auto & pm = cache.model.physicalModel;
	pm.enabled = true;
	pm.referenceScale = 4;
	pm.applyBenchmarkGpuScale = false;
	pm.zipMsPerMb = 0.0;
	pm.animSingleCoef = {500.0, 0.0, 0.0, 0.0};
	pm.mappingCoef = {9000.0, 0.0, 0.0};

	const ResourcePath mapped("SPRITES/CPRSMALL", EResType::ANIMATION);
	cache.model.resourceProfiles.insert(
		QStringLiteral("SPRITES/CPRSMALL|2"),
		{1024, 50, 20000, -1, 4200, 1, 2, 120000}
	);

	const Predictor predictor(cache, {4}, {1.0, 1.0, 1.0});

	std::set<ResourcePath> mappingTargets = {mapped};
	HighResGeneration::EstimateContext mappingCtx;
	mappingCtx.mappingTargets = &mappingTargets;
	const GenerationEstimate mappedEst =
		predictor.estimateResources({mapped}, EAlgorithm::SEEDVR2_3B, false, mappingCtx);
	EXPECT_EQ(mappedEst.exactResources, 1);
	EXPECT_EQ(mappedEst.estimatedBytes, 120000);
	EXPECT_EQ(mappedEst.estimatedMs, 4200);

	// Without mapping enabled, the mapping-recorded profile must not be reused as animSingle
	const GenerationEstimate directEst =
		predictor.estimateResources({mapped}, EAlgorithm::SEEDVR2_3B, false);
	EXPECT_EQ(directEst.exactResources, 0);
	EXPECT_EQ(directEst.fallbackResources, 1);
	EXPECT_EQ(directEst.estimatedMs, 500);
}

TEST(HighResEstimationPredictorTest, PhysicalModelUsesMappingOnlyStartupAndReportsOverheads)
{
	Cache cache;
	auto & pm = cache.model.physicalModel;
	pm.enabled = true;
	pm.referenceScale = 4;
	pm.applyBenchmarkGpuScale = false;
	pm.batchStartupMs = 45000.0;
	pm.mappingBatchStartupMs = 16000.0;
	pm.zipOverheadMs = 50.0;
	pm.zipMsPerMb = 64.0;
	pm.refineStartupMs = 40000.0;
	pm.refineImageMs = 40000.0;
	pm.refineFrameMs = 20000.0;
	pm.imageCoef = {1000.0, 0.0, 0.0};
	pm.mappingCoef = {2000.0, 0.0, 0.0};

	const ResourcePath mapped("SPRITES/AVWPHX", EResType::ANIMATION);
	const ResourcePath img("DATA/TBCSBACK", EResType::IMAGE);
	cache.model.resourceProfiles.insert(
		QStringLiteral("SPRITES/AVWPHX|2"),
		{4096, 8, 32768, -1, 2500, 1, 2, 1048576}
	);
	cache.model.resourceProfiles.insert(
		QStringLiteral("DATA/TBCSBACK|8"),
		{480000, 1, 1920000, -1, 22000, 1, 0, 2097152}
	);

	const Predictor predictor(cache, {4}, {1.0, 1.0, 1.0});
	std::set<ResourcePath> mappingTargets = {mapped};

	HighResGeneration::EstimateContext mappingOnlyCtx;
	mappingOnlyCtx.mappingTargets = &mappingTargets;
	mappingOnlyCtx.packedCategoryCount = 1;
	const GenerationEstimate mapOnlyEst = predictor.estimateResources(
		{mapped},
		EAlgorithm::KANDINSKY_IMAGESR_20_FLASH,
		false,
		mappingOnlyCtx
	);
	EXPECT_EQ(mapOnlyEst.estimatedStartupMs, 16000);
	EXPECT_EQ(mapOnlyEst.estimatedZipMs, 50 + 64);
	EXPECT_EQ(mapOnlyEst.estimatedRefineMs, 0);
	EXPECT_EQ(mapOnlyEst.estimatedMs, 2500 + 16000 + 50 + 64);

	HighResGeneration::EstimateContext mixedCtx;
	mixedCtx.mappingTargets = &mappingTargets;
	mixedCtx.packedCategoryCount = 2;
	mixedCtx.refineImageCount = 1;
	const GenerationEstimate mixedEst = predictor.estimateResources(
		{mapped, img},
		EAlgorithm::KANDINSKY_IMAGESR_20_FLASH,
		false,
		mixedCtx
	);
	EXPECT_EQ(mixedEst.estimatedStartupMs, 45000);
	EXPECT_EQ(mixedEst.estimatedZipMs, 100 + 3 * 64);
	EXPECT_EQ(mixedEst.estimatedRefineMs, 80000);
	EXPECT_EQ(mixedEst.estimatedMs, 2500 + 22000 + 45000 + 100 + 3 * 64 + 80000);
}
