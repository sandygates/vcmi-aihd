/*
 * Types.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace HighResPipeline
{
using AssetId = std::string;

enum class AssetKind
{
	IMAGE,
	ANIMATION,
};

enum class PixelFormat
{
	RGBA8,
	BGRA8,
};

struct Extent
{
	uint32_t width = 0;
	uint32_t height = 0;

	bool isValid() const
	{
		return width > 0 && height > 0;
	}

	bool operator==(const Extent &) const = default;
};

Extent scaledExtent(const Extent & source, int scale);

struct ImageBuffer
{
	Extent extent;
	uint32_t stride = 0;
	PixelFormat format = PixelFormat::RGBA8;
	std::shared_ptr<const void> pixels;
};

using ImageRef = std::shared_ptr<const ImageBuffer>;

struct FrameData
{
	ImageRef image;
	ImageRef mask;
	Extent sourceExtent;
	Extent currentExtent;
	double nominalScale = 1.0;
};

struct AssetPayload
{
	AssetId id;
	AssetKind kind = AssetKind::IMAGE;
	int targetScale = 4;
	std::vector<FrameData> frames;
	std::shared_ptr<const void> layout;
	std::map<std::string, std::string> attributes;
};

struct ScaledFrame
{
	int scale = 1;
	ImageRef image;
	ImageRef mask;
};

struct ScaledAsset
{
	AssetId id;
	AssetKind kind = AssetKind::IMAGE;
	std::vector<ScaledFrame> frames;
	std::shared_ptr<const void> layout;
	std::map<std::string, std::string> attributes;
};

struct EncodedArtifact
{
	std::string relativePath;
	std::string kind;
	std::vector<std::byte> bytes;
};

struct EncodedAsset
{
	AssetId id;
	std::vector<EncodedArtifact> artifacts;
};

struct CommittedAsset
{
	AssetId id;
	std::vector<std::string> paths;
};

struct AssetRequest
{
	AssetId id;
	AssetKind kind = AssetKind::IMAGE;
	int targetScale = 4;
};
}
