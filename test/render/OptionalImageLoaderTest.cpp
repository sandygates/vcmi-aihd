/*
 * OptionalImageLoaderTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "../../client/render/OptionalImageLoader.h"

#include <memory>
#include <new>
#include <stdexcept>

namespace test
{

/// Covers fallback behavior for optional HD image candidates that fail to load.
class OptionalImageLoaderTest : public ::testing::Test
{
};

TEST_F(OptionalImageLoaderTest, ReturnsLoadedCandidate)
{
	OptionalImageLoader loader("SPRITES4X/EXAMPLE", 0, 1, 4);
	auto result = loader.tryLoad([] { return std::make_shared<int>(7); });

	ASSERT_NE(result, nullptr);
	EXPECT_EQ(*result, 7);
}

TEST_F(OptionalImageLoaderTest, TreatsLoadFailureAsMissingCandidate)
{
	OptionalImageLoader loader("SPRITES4X/EXAMPLE", 0, 1, 4);
	auto result = loader.tryLoad([] () -> std::shared_ptr<int>
	{
		// Simulates a stale ZIP directory offset after the archive was replaced.
		throw std::runtime_error("Failed to locate resource in ZIP archive (error -103)");
	});

	EXPECT_EQ(result, nullptr);
}

TEST_F(OptionalImageLoaderTest, AllowsFallbackAfterFailedCandidate)
{
	OptionalImageLoader loader("SPRITES4X/EXAMPLE", 0, 1, 4);
	auto failed = loader.tryLoad([] () -> std::shared_ptr<int>
	{
		throw std::runtime_error("Failed to locate resource in ZIP archive (error -103)");
	});
	auto fallback = loader.tryLoad([] { return std::make_shared<int>(3); });

	EXPECT_EQ(failed, nullptr);
	ASSERT_NE(fallback, nullptr);
	EXPECT_EQ(*fallback, 3);
}

TEST_F(OptionalImageLoaderTest, PropagatesAllocationFailure)
{
	OptionalImageLoader loader("SPRITES4X/EXAMPLE", 0, 1, 4);

	EXPECT_THROW(
		loader.tryLoad([] () -> std::shared_ptr<int> { throw std::bad_alloc(); }),
		std::bad_alloc
	);
}

}
