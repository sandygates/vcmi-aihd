/*
 * MvpStages.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "MvpStages.h"

#include "ImageCodec.h"
#include "ImageMemoryCache.h"
#include "RealEsrganBackend.h"
#include "RealEsrganProcess.h"
#include "SeedVr2Backend.h"
#include "TerrainTileUpscaler.h"

#if defined(HIGHRES_REALESRGAN_HAS_GFPGAN)
#include "generation/inference/GFPGANFaceRestorer.h"

#include <QImage>
#endif

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace HighResMvp
{
std::string seedVr2CacheKey(
	const std::wstring & model,
	int outputScale,
	int seed,
	const std::string & contentHash
)
{
	const bool isKandinsky =
		model == L"kandinsky_imagesr_20_flash"
		|| model == L"kandinsky-imagesr-2.0-flash";
	return "seedvr2:" + wideToUtf8(model)
		+ (isKandinsky ? ":ycc2414c3:" : ":")
		+ std::to_string(outputScale) + ":s"
		+ std::to_string(seed) + ":" + contentHash;
}

namespace
{
constexpr int maxDenoiseRadius = 8;
constexpr int denoiseColorDistanceMax = 4 * 255 * 255;

void rasterizePolygon(
	const std::vector<ManifestRefineContourPoint> & points,
	double scale,
	uint32_t width,
	uint32_t height,
	uint8_t value,
	std::vector<uint8_t> & mask
)
{
	if(points.size() < 3 || width == 0 || height == 0)
		return;
	double minY = points.front().y * scale;
	double maxY = minY;
	for(const ManifestRefineContourPoint & point : points)
	{
		const double sy = point.y * scale;
		minY = std::min(minY, sy);
		maxY = std::max(maxY, sy);
	}
	const int yStart = std::max(0, static_cast<int>(std::floor(minY)));
	const int yEnd = std::min(
		static_cast<int>(height) - 1,
		static_cast<int>(std::ceil(maxY))
	);
	if(yStart > yEnd)
		return;

	std::vector<double> intersections;
	intersections.reserve(points.size());
	const size_t n = points.size();
	for(int y = yStart; y <= yEnd; ++y)
	{
		const double sampleY = static_cast<double>(y) + 0.5;
		intersections.clear();
		for(size_t i = 0; i < n; ++i)
		{
			const size_t j = (i + 1) % n;
			const double y0 = points[i].y * scale;
			const double y1 = points[j].y * scale;
			if((y0 <= sampleY && y1 > sampleY) || (y1 <= sampleY && y0 > sampleY))
			{
				const double x0 = points[i].x * scale;
				const double x1 = points[j].x * scale;
				const double t = (sampleY - y0) / (y1 - y0);
				intersections.push_back(x0 + t * (x1 - x0));
			}
		}
		std::sort(intersections.begin(), intersections.end());
		const size_t rowOffset = static_cast<size_t>(y) * width;
		for(size_t k = 0; k + 1 < intersections.size(); k += 2)
		{
			const int x0 = std::max(
				0,
				static_cast<int>(std::ceil(intersections[k] - 0.5))
			);
			const int x1 = std::min(
				static_cast<int>(width) - 1,
				static_cast<int>(std::floor(intersections[k + 1] - 0.5))
			);
			for(int x = x0; x <= x1; ++x)
				mask[rowOffset + static_cast<size_t>(x)] = value;
		}
	}
}

void boxBlurSeparable(
	std::vector<float> & data,
	uint32_t width,
	uint32_t height,
	int radius
)
{
	if(radius <= 0 || width == 0 || height == 0)
		return;
	std::vector<float> temp(data.size(), 0.0f);
	const int w = static_cast<int>(width);
	const int h = static_cast<int>(height);
	const float denom = static_cast<float>(2 * radius + 1);
	for(int y = 0; y < h; ++y)
	{
		const size_t row = static_cast<size_t>(y) * width;
		float sum = 0.0f;
		for(int dx = -radius; dx <= radius; ++dx)
			sum += data[row + static_cast<size_t>(std::clamp(dx, 0, w - 1))];
		for(int x = 0; x < w; ++x)
		{
			temp[row + static_cast<size_t>(x)] = sum / denom;
			const int removeX = std::clamp(x - radius, 0, w - 1);
			const int addX = std::clamp(x + radius + 1, 0, w - 1);
			sum += data[row + static_cast<size_t>(addX)]
				- data[row + static_cast<size_t>(removeX)];
		}
	}
	for(int x = 0; x < w; ++x)
	{
		float sum = 0.0f;
		for(int dy = -radius; dy <= radius; ++dy)
			sum += temp[static_cast<size_t>(std::clamp(dy, 0, h - 1)) * width + static_cast<size_t>(x)];
		for(int y = 0; y < h; ++y)
		{
			data[static_cast<size_t>(y) * width + static_cast<size_t>(x)] = sum / denom;
			const int removeY = std::clamp(y - radius, 0, h - 1);
			const int addY = std::clamp(y + radius + 1, 0, h - 1);
			sum += temp[static_cast<size_t>(addY) * width + static_cast<size_t>(x)]
				- temp[static_cast<size_t>(removeY) * width + static_cast<size_t>(x)];
		}
	}
}

const std::vector<float> & denoiseColorWeights(float colorSigma)
{
	static std::mutex weightsMutex;
	static std::map<float, std::vector<float>> weightsBySigma;
	const std::lock_guard lock(weightsMutex);
	auto found = weightsBySigma.find(colorSigma);
	if(found != weightsBySigma.end())
		return found->second;

	std::vector<float> weights(denoiseColorDistanceMax + 1);
	const float scale = 2.0f * colorSigma * colorSigma;
	for(int distance = 0; distance <= denoiseColorDistanceMax; ++distance)
	{
		weights[distance] = std::exp(
			-static_cast<float>(distance) / scale
		);
	}
	return weightsBySigma.emplace(colorSigma, std::move(weights))
		.first->second;
}

int squaredColorDistance(
	const unsigned char * center,
	const unsigned char * neighbor
)
{
	const int centerAlpha = center[3];
	const int neighborAlpha = neighbor[3];
	const int centerRed = center[0] * centerAlpha / 255;
	const int centerGreen = center[1] * centerAlpha / 255;
	const int centerBlue = center[2] * centerAlpha / 255;
	const int neighborRed = neighbor[0] * neighborAlpha / 255;
	const int neighborGreen = neighbor[1] * neighborAlpha / 255;
	const int neighborBlue = neighbor[2] * neighborAlpha / 255;

	const int red = centerRed - neighborRed;
	const int green = centerGreen - neighborGreen;
	const int blue = centerBlue - neighborBlue;
	const int alpha = centerAlpha - neighborAlpha;
	return red * red + green * green + blue * blue + alpha * alpha;
}

bool isCancelled(
	HighResPipeline::StageContext & context,
	const std::atomic_bool & stageCancelled
)
{
	return stageCancelled.load(std::memory_order_acquire)
		|| context.cancellation.isCancelled();
}

bool resizeMaskAlpha(
	const DecodedImage & mask,
	uint32_t width,
	uint32_t height,
	std::vector<unsigned char> & alpha,
	std::string & error
)
{
	if(mask.pixels.size() != static_cast<size_t>(mask.width) * mask.height * 4
		|| mask.width == 0
		|| mask.height == 0
		|| width == 0
		|| height == 0)
	{
		error = "Scale finalization requires a valid alpha mask.";
		return false;
	}

	if(!resizeAlphaXbrz(mask, width, height, alpha, error))
		return false;
	return true;
}

std::shared_ptr<const HighResPipeline::ImageBuffer> makeImageBuffer(
	std::vector<unsigned char> pixels,
	uint32_t width,
	uint32_t height
)
{
	auto owner = std::make_shared<std::vector<unsigned char>>(std::move(pixels));
	auto buffer = std::make_shared<HighResPipeline::ImageBuffer>();
	buffer->extent = HighResPipeline::Extent{
		width,
		height,
	};
	buffer->stride = width * 4;
	buffer->format = HighResPipeline::PixelFormat::RGBA8;
	buffer->pixels = std::shared_ptr<const void>(owner, owner->data());
	return buffer;
}

constexpr uint32_t oreMineEdgeBandOriginalPixels = 5;
constexpr double oreMineGrainStrength = 0.55;
constexpr double cutoutEdgeLumaMargin = 10.0;
constexpr double cutoutEdgeDarkLimit = 100.0;
constexpr double cutoutEdgeMinBright = 150.0;
constexpr double cutoutEdgeMinContrast = 30.0;
constexpr uint32_t cutoutEdgeContrastRadiusOriginalPixels = 2;

std::vector<float> inwardDistanceFromTransparent(
	const DecodedImage & image,
	unsigned char threshold
)
{
	const size_t pixelCount = static_cast<size_t>(image.width) * image.height;
	constexpr float outsideDistance = 1e9f;
	constexpr float diagonal = 1.41421356f;
	std::vector<float> distance(pixelCount, outsideDistance);
	for(size_t pixel = 0; pixel < pixelCount; ++pixel)
	{
		if(image.pixels[pixel * 4 + 3] < threshold)
			distance[pixel] = 0.0f;
	}
	for(uint32_t y = 0; y < image.height; ++y)
	{
		for(uint32_t x = 0; x < image.width; ++x)
		{
			const size_t pixel = static_cast<size_t>(y) * image.width + x;
			if(distance[pixel] <= 0.0f)
				continue;
			float current = distance[pixel];
			if(x > 0)
				current = std::min(current, distance[pixel - 1] + 1.0f);
			if(y > 0)
			{
				current = std::min(current, distance[pixel - image.width] + 1.0f);
				if(x > 0)
				{
					current = std::min(
						current,
						distance[pixel - image.width - 1] + diagonal
					);
				}
				if(x + 1 < image.width)
				{
					current = std::min(
						current,
						distance[pixel - image.width + 1] + diagonal
					);
				}
			}
			distance[pixel] = current;
		}
	}
	for(uint32_t y = image.height; y-- > 0;)
	{
		for(uint32_t x = image.width; x-- > 0;)
		{
			const size_t pixel = static_cast<size_t>(y) * image.width + x;
			if(distance[pixel] <= 0.0f)
				continue;
			float current = distance[pixel];
			if(x + 1 < image.width)
				current = std::min(current, distance[pixel + 1] + 1.0f);
			if(y + 1 < image.height)
			{
				current = std::min(current, distance[pixel + image.width] + 1.0f);
				if(x + 1 < image.width)
				{
					current = std::min(
						current,
						distance[pixel + image.width + 1] + diagonal
					);
				}
				if(x > 0)
				{
					current = std::min(
						current,
						distance[pixel + image.width - 1] + diagonal
					);
				}
			}
			distance[pixel] = current;
		}
	}
	return distance;
}

RealEsrganBackendStatus restoreCutoutEdgeColors(
	const DecodedImage & source,
	DecodedImage & upscaled,
	uint32_t outputScale,
	std::string & error,
	HighResPipeline::CancellationToken & cancellation
)
{
	// xBRZ radius (2) + cutout contrast radius (2) = 4; keep 6px margin for exact edge matches.
	constexpr uint32_t cutoutCropPadding = 6;
	const std::vector<const DecodedImage *> single{&source};
	const TransparentInferenceBounds bounds =
		computeTransparentAnimationBounds(single, cutoutCropPadding);
	if(!bounds.hasVisible)
		return RealEsrganBackendStatus::COMPLETED;

	const bool isSubregion =
		bounds.x != 0
		|| bounds.y != 0
		|| bounds.width != source.width
		|| bounds.height != source.height;
	DecodedImage croppedSource;
	const DecodedImage * xbrzSource = &source;
	if(isSubregion)
	{
		if(!cropImage(
			   source,
			   static_cast<int>(bounds.x),
			   static_cast<int>(bounds.y),
			   bounds.width,
			   bounds.height,
			   croppedSource,
			   error
		   ))
		{
			return RealEsrganBackendStatus::FAILED;
		}
		xbrzSource = &croppedSource;
	}

	DecodedImage guide;
	const RealEsrganBackendStatus status = upscaleXbrz(
		*xbrzSource,
		outputScale,
		guide,
		error,
		cancellation
	);
	if(status != RealEsrganBackendStatus::COMPLETED)
		return status;
	const uint32_t expectedGuideWidth = xbrzSource->width * outputScale;
	const uint32_t expectedGuideHeight = xbrzSource->height * outputScale;
	if(guide.width != expectedGuideWidth
		|| guide.height != expectedGuideHeight
		|| upscaled.width != source.width * outputScale
		|| upscaled.height != source.height * outputScale)
	{
		error = "Cutout edge guide has an unexpected output extent.";
		return RealEsrganBackendStatus::FAILED;
	}

	const uint32_t outOffsetX = bounds.x * outputScale;
	const uint32_t outOffsetY = bounds.y * outputScale;
	const size_t pixelCount = static_cast<size_t>(guide.width) * guide.height;
	std::vector<float> guideLuma(pixelCount);
	std::vector<float> outputLuma(pixelCount);
	for(uint32_t y = 0; y < guide.height; ++y)
	{
		const size_t guideRow = static_cast<size_t>(y) * guide.width;
		const size_t upscaledRow =
			static_cast<size_t>(outOffsetY + y) * upscaled.width + outOffsetX;
		for(uint32_t x = 0; x < guide.width; ++x)
		{
			const size_t pixel = guideRow + x;
			const unsigned char * guidePixel = guide.pixels.data() + pixel * 4;
			const unsigned char * outputPixel =
				upscaled.pixels.data() + (upscaledRow + x) * 4;
			guideLuma[pixel] = static_cast<float>(
				0.299 * guidePixel[0]
				+ 0.587 * guidePixel[1]
				+ 0.114 * guidePixel[2]
			);
			outputLuma[pixel] = static_cast<float>(
				0.299 * outputPixel[0]
				+ 0.587 * outputPixel[1]
				+ 0.114 * outputPixel[2]
			);
		}
	}

	const int radius = static_cast<int>(
		cutoutEdgeContrastRadiusOriginalPixels * outputScale
	);
	for(uint32_t y = 0; y < guide.height; ++y)
	{
		if((y & 31U) == 0 && cancellation.isCancelled())
			return RealEsrganBackendStatus::CANCELLED;
		const size_t upscaledRow =
			static_cast<size_t>(outOffsetY + y) * upscaled.width + outOffsetX;
		for(uint32_t x = 0; x < guide.width; ++x)
		{
			const size_t pixel = static_cast<size_t>(y) * guide.width + x;
			const size_t guideOffset = pixel * 4;
			if(guide.pixels[guideOffset + 3] < 128)
				continue;
			const double sourceLuma = guideLuma[pixel];
			if(sourceLuma < cutoutEdgeDarkLimit)
				continue;
			const double allowedMinimum = sourceLuma - cutoutEdgeLumaMargin;
			if(outputLuma[pixel] >= allowedMinimum)
				continue;

			float localBrightest = sourceLuma;
			for(int dy = -radius; dy <= radius; ++dy)
			{
				const int ny = static_cast<int>(y) + dy;
				if(ny < 0 || ny >= static_cast<int>(guide.height))
					continue;
				for(int dx = -radius; dx <= radius; ++dx)
				{
					const int nx = static_cast<int>(x) + dx;
					if(nx < 0 || nx >= static_cast<int>(guide.width))
						continue;
					const size_t neighbor =
						static_cast<size_t>(ny) * guide.width
						+ static_cast<size_t>(nx);
					if(guide.pixels[neighbor * 4 + 3] >= 128)
					{
						localBrightest = std::max(
							localBrightest,
							guideLuma[neighbor]
						);
					}
				}
			}
			if(localBrightest < cutoutEdgeMinBright
				|| localBrightest - outputLuma[pixel] < cutoutEdgeMinContrast)
			{
				continue;
			}

			const size_t upscaledOffset = (upscaledRow + x) * 4;
			const double lift = allowedMinimum - outputLuma[pixel];
			for(size_t channel = 0; channel < 3; ++channel)
			{
				upscaled.pixels[upscaledOffset + channel] = static_cast<unsigned char>(
					std::clamp(
						std::lround(
							static_cast<double>(upscaled.pixels[upscaledOffset + channel])
							+ lift
						),
						0L,
						255L
					)
				);
			}
		}
	}
	return !cancellation.isCancelled()
		? RealEsrganBackendStatus::COMPLETED
		: RealEsrganBackendStatus::CANCELLED;
}

RealEsrganBackendStatus preserveOreMineDetail(
	const DecodedImage & source,
	DecodedImage & upscaled,
	uint32_t outputScale,
	std::string & error,
	HighResPipeline::CancellationToken & cancellation
)
{
	DecodedImage guide;
	const RealEsrganBackendStatus status = upscaleXbrz(
		source,
		outputScale,
		guide,
		error,
		cancellation
	);
	if(status != RealEsrganBackendStatus::COMPLETED)
		return status;
	if(guide.width != upscaled.width
		|| guide.height != upscaled.height
		|| guide.pixels.size() != upscaled.pixels.size())
	{
		error = "Ore mine xBRZ detail guide has an unexpected output extent.";
		return RealEsrganBackendStatus::FAILED;
	}

	DecodedImage grainedGuide = guide;
	if(!applySpriteTerrainGrain(
		   source,
		   grainedGuide,
		   outputScale,
		   cancellation
	   ))
		return RealEsrganBackendStatus::CANCELLED;

	const size_t pixelCount = static_cast<size_t>(guide.width) * guide.height;
	const std::vector<float> distance = inwardDistanceFromTransparent(guide, 128);

	const float bandWidth =
		static_cast<float>(oreMineEdgeBandOriginalPixels * outputScale);
	for(size_t pixel = 0; pixel < pixelCount; ++pixel)
	{
		const size_t offset = pixel * 4;
		if(guide.pixels[offset + 3] < 128)
			continue;
		const float pixelDistance = distance[pixel];
		if(pixelDistance >= bandWidth)
			continue;
		const float normalized = std::clamp(
			(pixelDistance - 1.0f) / std::max(bandWidth - 1.0f, 1.0f),
			0.0f,
			1.0f
		);
		const double weight = 1.0 - static_cast<double>(
			normalized * normalized * (3.0f - 2.0f * normalized)
		);
		for(size_t channel = 0; channel < 3; ++channel)
		{
			const double grain =
				static_cast<int>(grainedGuide.pixels[offset + channel])
				- static_cast<int>(guide.pixels[offset + channel]);
			const double value =
				upscaled.pixels[offset + channel]
				+ grain * weight * oreMineGrainStrength;
			upscaled.pixels[offset + channel] = static_cast<unsigned char>(
				std::clamp(std::lround(value), 0L, 255L)
			);
		}
	}
	return RealEsrganBackendStatus::COMPLETED;
}
}

InputDecodeStage::InputDecodeStage(
	std::filesystem::path inputPath,
	int quantizationBits,
	std::shared_ptr<const DecodedImage> inputImage
)
	: inputPath(std::move(inputPath))
	, quantizationBits(quantizationBits)
	, inputImage(std::move(inputImage))
{}

std::string InputDecodeStage::name() const
{
	return "Decode";
}

std::future<HighResPipeline::Result<HighResPipeline::AssetPayload>> InputDecodeStage::submit(
	HighResPipeline::AssetRequest input,
	HighResPipeline::StageContext & context
)
{
	return std::async(
		std::launch::deferred,
		[this, input = std::move(input), &context]() mutable -> HighResPipeline::Result<HighResPipeline::AssetPayload>
		{
			if(isCancelled(context, cancelled))
				return HighResPipeline::cancelledError(name(), input.id);

			DecodedImage image;
			std::string error;
			ImageDecodeTimings decodeTimings;
			if(inputImage)
			{
				image = *inputImage;
				decodeTimings.sourceReadUs = 0;
				decodeTimings.decodeUs = 0;
			}
			else if(!decodeImage(inputPath, image, error, &decodeTimings))
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::INVALID_INPUT,
					name(),
					input.id,
					std::move(error),
				};
			}

			const std::string contentHash = hashImage(image);
			if(contentHash.empty())
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					input.id,
					"Failed to hash the decoded image.",
				};
			}

			HighResPipeline::FrameData frame;
			frame.sourceExtent = HighResPipeline::Extent{
				image.width,
				image.height,
			};
			frame.currentExtent = frame.sourceExtent;
			bool hasTransparency = false;
			for(size_t index = 3; index < image.pixels.size(); index += 4)
			{
				if(image.pixels[index] != 255)
				{
					hasTransparency = true;
					break;
				}
			}
			if(hasTransparency)
			{
				std::vector<unsigned char> maskPixels = image.pixels;
				frame.mask = makeImageBuffer(
					std::move(maskPixels),
					image.width,
					image.height
				);
			}
			frame.image = makeImageBuffer(
				std::move(image.pixels),
				image.width,
				image.height
			);

			HighResPipeline::AssetPayload payload;
			payload.id = std::move(input.id);
			payload.kind = input.kind;
			payload.targetScale = input.targetScale;
			payload.frames.push_back(std::move(frame));
			payload.attributes["contentHash"] = contentHash;
			payload.attributes["sourceReadUs"] = std::to_string(
				decodeTimings.sourceReadUs
			);
			payload.attributes["decodeUs"] = std::to_string(
				decodeTimings.decodeUs
			);
			payload.attributes["quantizationBits"] = std::to_string(
				quantizationBits > 0 ? quantizationBits : image.quantizationBits
			);

			context.progress.report(HighResPipeline::ProgressEvent{
				name(),
				payload.id,
				1,
				1,
			});
			return HighResPipeline::Result<HighResPipeline::AssetPayload>(std::move(payload));
		}
	);
}

void InputDecodeStage::closeInput()
{}

void InputDecodeStage::cancel()
{
	cancelled.store(true, std::memory_order_release);
}

RealEsrganStage::RealEsrganStage(MvpConfig config)
	: config(std::move(config))
{}

std::string RealEsrganStage::name() const
{
	return "Upscale";
}

std::future<HighResPipeline::Result<HighResPipeline::AssetPayload>> RealEsrganStage::submit(
	HighResPipeline::AssetPayload payload,
	HighResPipeline::StageContext & context
)
{
	return std::async(
		std::launch::deferred,
		[this, payload = std::move(payload), &context]() mutable -> HighResPipeline::Result<HighResPipeline::AssetPayload>
		{
			if(isCancelled(context, cancelled))
				return HighResPipeline::cancelledError(name(), payload.id);
			if(payload.frames.size() != 1)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::UNSUPPORTED,
					name(),
					payload.id,
					"Real-ESRGAN MVP supports exactly one image per input.",
				};
			}

			context.progress.report(HighResPipeline::ProgressEvent{
				name(),
				payload.id,
				0,
				1,
			});

			if(payload.frames.front().image == nullptr)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					payload.id,
					"Decoded image data is missing.",
				};
			}
			const auto hashIt = payload.attributes.find("contentHash");
			if(hashIt == payload.attributes.end())
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					payload.id,
					"Image content hash is missing.",
				};
			}

			const std::string & hash = hashIt->second;
			const bool preserveMineDetail =
				config.preserveMineDetail && !config.terrainTile;
			const bool restoreCutoutEdges =
				config.restoreCutoutEdgeColors
				&& !config.terrainTile
				&& payload.frames.front().mask != nullptr;
			const int outputScale = config.terrainTile
				? payload.targetScale
				: 4;
			const HighResPipeline::Extent expected = HighResPipeline::scaledExtent(
				payload.frames.front().sourceExtent,
				outputScale
			);
			std::string cacheKey = config.terrainTile
				? "terrain-xbrz-v4:"
					+ std::to_string(outputScale) + ":" + hash
				: "realesrgan:" + wideToUtf8(config.model) + ":" + hash;
			if(preserveMineDetail)
				cacheKey += ":ore-mine-edge-v2";
			if(restoreCutoutEdges)
				cacheKey += ":source-guided-cutout-v1";

			DecodedImage outputImage;
			std::string error;
			bool cacheClaimed = false;
			struct CacheClaimGuard
			{
				ImageMemoryCache * cache = nullptr;
				std::string key;
				bool active = false;

				~CacheClaimGuard()
				{
					if(active && cache != nullptr)
						cache->finishClaim(key, std::nullopt);
				}

				void commit(DecodedImage image)
				{
					if(active && cache != nullptr)
					{
						active = false;
						cache->finishClaim(key, std::move(image));
					}
				}
			};
			CacheClaimGuard claimGuard;
			if(config.cache)
			{
				const auto cached = config.cache->getOrClaim(
					cacheKey,
					cacheClaimed,
					[&context, this]()
					{
						return isCancelled(context, cancelled);
					}
				);
				if(cacheClaimed)
				{
					claimGuard.cache = config.cache.get();
					claimGuard.key = cacheKey;
					claimGuard.active = true;
				}
				if(cached)
					outputImage = *cached;
				else if(!cacheClaimed && isCancelled(context, cancelled))
					return HighResPipeline::cancelledError(name(), payload.id);
			}

			if(outputImage.width != expected.width
				|| outputImage.height != expected.height)
			{
				outputImage = {};
				if(!config.terrainTile && config.realEsrganBackend == nullptr)
				{
					return HighResPipeline::StageError{
						HighResPipeline::ErrorKind::FATAL,
						name(),
						payload.id,
						"Real-ESRGAN backend is not configured.",
					};
				}
				const HighResPipeline::ImageBuffer & source = *payload.frames.front().image;
				const auto * sourceBytes =
					static_cast<const unsigned char *>(source.pixels.get());
				if(sourceBytes == nullptr
					|| source.format != HighResPipeline::PixelFormat::RGBA8)
				{
					return HighResPipeline::StageError{
						HighResPipeline::ErrorKind::FATAL,
						name(),
						payload.id,
						"Real-ESRGAN requires an RGBA8 image.",
					};
				}
				DecodedImage sourceImage;
				sourceImage.width = source.extent.width;
				sourceImage.height = source.extent.height;
				sourceImage.quantizationBits =
					config.quantizationBits > 0 ? config.quantizationBits : 8;
				sourceImage.pixels.assign(
					sourceBytes,
					sourceBytes + static_cast<size_t>(source.extent.width)
						* source.extent.height
						* 4
				);

				const RealEsrganBackendStatus backendStatus = config.terrainTile
					? upscaleTerrainTile(
						sourceImage,
						static_cast<uint32_t>(outputScale),
						outputImage,
						error,
						context.cancellation,
						config.terrainFamily.get(),
						config.terrainFrameIndex
					)
					: config.realEsrganBackend->upscale(
						sourceImage,
						outputImage,
						error,
						context.cancellation
					);
				if(backendStatus == RealEsrganBackendStatus::CANCELLED)
					return HighResPipeline::cancelledError(name(), payload.id);
				if(backendStatus == RealEsrganBackendStatus::FAILED)
				{
					return HighResPipeline::StageError{
						HighResPipeline::ErrorKind::FATAL,
						name(),
						payload.id,
						std::move(error),
					};
				}
				if(preserveMineDetail)
				{
					const RealEsrganBackendStatus detailStatus =
						preserveOreMineDetail(
							sourceImage,
							outputImage,
							static_cast<uint32_t>(outputScale),
							error,
							context.cancellation
						);
					if(detailStatus == RealEsrganBackendStatus::CANCELLED)
						return HighResPipeline::cancelledError(name(), payload.id);
					if(detailStatus == RealEsrganBackendStatus::FAILED)
					{
						return HighResPipeline::StageError{
							HighResPipeline::ErrorKind::FATAL,
							name(),
							payload.id,
							std::move(error),
						};
					}
				}
				if(restoreCutoutEdges)
				{
					const RealEsrganBackendStatus edgeStatus =
						restoreCutoutEdgeColors(
							sourceImage,
							outputImage,
							static_cast<uint32_t>(outputScale),
							error,
							context.cancellation
						);
					if(edgeStatus == RealEsrganBackendStatus::CANCELLED)
						return HighResPipeline::cancelledError(name(), payload.id);
					if(edgeStatus == RealEsrganBackendStatus::FAILED)
					{
						return HighResPipeline::StageError{
							HighResPipeline::ErrorKind::FATAL,
							name(),
							payload.id,
							std::move(error),
						};
					}
				}
				if(isCancelled(context, cancelled))
					return HighResPipeline::cancelledError(name(), payload.id);
				if(claimGuard.active)
					claimGuard.commit(outputImage);
				else if(config.cache)
					config.cache->put(cacheKey, outputImage);
			}

			if(outputImage.width != expected.width || outputImage.height != expected.height)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					payload.id,
					"Real-ESRGAN returned an unexpected output extent.",
				};
			}

			payload.frames.front().image = makeImageBuffer(
				std::move(outputImage.pixels),
				outputImage.width,
				outputImage.height
			);
			payload.frames.front().currentExtent = expected;
			payload.frames.front().nominalScale = outputScale;
			if(config.terrainTile)
				payload.frames.front().mask.reset();
			if(preserveMineDetail)
				payload.attributes["preserveMineEdges"] = "1";
			if(restoreCutoutEdges)
				payload.attributes["restoreCutoutEdgeColors"] = "1";
			payload.attributes["realEsrganBackend"] =
				config.terrainTile
				? std::string("xbrz-terrain-adaptive-grain-seam")
				: (config.realEsrganBackend == nullptr
					? std::string()
					: config.realEsrganBackend->name());
			context.progress.report(HighResPipeline::ProgressEvent{
				name(),
				payload.id,
				1,
				1,
			});
			return HighResPipeline::Result<HighResPipeline::AssetPayload>(std::move(payload));
		}
	);
}

void RealEsrganStage::closeInput()
{}

void RealEsrganStage::cancel()
{
	cancelled.store(true, std::memory_order_release);
}

SeedVr2Stage::SeedVr2Stage(MvpConfig config)
	: config(std::move(config))
{}

std::string SeedVr2Stage::name() const
{
	return "Upscale";
}

std::future<HighResPipeline::Result<HighResPipeline::AssetPayload>> SeedVr2Stage::submit(
	HighResPipeline::AssetPayload payload,
	HighResPipeline::StageContext & context
)
{
	return std::async(
		std::launch::deferred,
		[this, payload = std::move(payload), &context]() mutable
			-> HighResPipeline::Result<HighResPipeline::AssetPayload>
		{
			if(isCancelled(context, cancelled))
				return HighResPipeline::cancelledError(name(), payload.id);
			if(payload.frames.size() != 1)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::UNSUPPORTED,
					name(),
					payload.id,
					"SeedVR2 supports exactly one image per input.",
				};
			}
			if(payload.frames.front().image == nullptr)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					payload.id,
					"Decoded image data is missing.",
				};
			}
			const auto hashIt = payload.attributes.find("contentHash");
			if(hashIt == payload.attributes.end())
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					payload.id,
					"Image content hash is missing.",
				};
			}

			const std::string & hash = hashIt->second;
			const int outputScale = 4;
			const HighResPipeline::Extent expected = HighResPipeline::scaledExtent(
				payload.frames.front().sourceExtent,
				outputScale
			);
			const int effectiveSeed = config.seedVr2Seed.value_or(
				config.seedVr2Backend != nullptr
					? config.seedVr2Backend->defaultSeed()
					: defaultSeedVr2Seed
			);
			const std::string cacheKey = seedVr2CacheKey(
				config.model,
				outputScale,
				effectiveSeed,
				hash
			);

			DecodedImage outputImage;
			std::string error;
			if(config.seedVr2Precomputed)
			{
				auto precomputed =
					config.seedVr2Precomputed->take(cacheKey + "#" + payload.id);
				if(!precomputed)
					precomputed = config.seedVr2Precomputed->take(cacheKey);
				if(precomputed
					&& precomputed->width == expected.width
					&& precomputed->height == expected.height)
				{
					outputImage = *precomputed;
					if(config.cache)
						config.cache->put(cacheKey, outputImage);
				}
			}
			if(config.cache)
			{
				if(outputImage.width != expected.width
					|| outputImage.height != expected.height)
				{
					const auto cached = config.cache->get(cacheKey);
					if(cached)
						outputImage = *cached;
				}
			}

			if(outputImage.width != expected.width
				|| outputImage.height != expected.height)
			{
				outputImage = {};
				if(config.seedVr2Backend == nullptr)
				{
					return HighResPipeline::StageError{
						HighResPipeline::ErrorKind::FATAL,
						name(),
						payload.id,
						"SeedVR2 backend is not configured.",
					};
				}
				const HighResPipeline::ImageBuffer & source =
					*payload.frames.front().image;
				const auto * sourceBytes =
					static_cast<const unsigned char *>(source.pixels.get());
				if(sourceBytes == nullptr
					|| source.format != HighResPipeline::PixelFormat::RGBA8)
				{
					return HighResPipeline::StageError{
						HighResPipeline::ErrorKind::FATAL,
						name(),
						payload.id,
						"SeedVR2 requires an RGBA8 image.",
					};
				}
				DecodedImage sourceImage;
				sourceImage.width = source.extent.width;
				sourceImage.height = source.extent.height;
				sourceImage.quantizationBits =
					config.quantizationBits > 0 ? config.quantizationBits : 8;
				sourceImage.pixels.assign(
					sourceBytes,
					sourceBytes + static_cast<size_t>(source.extent.width)
						* source.extent.height * 4
				);

				const SeedVr2BackendStatus backendStatus =
					config.seedVr2Backend->upscale(
						sourceImage,
						outputImage,
						outputScale,
						error,
						context.cancellation,
						config.seedVr2Seed
					);
				if(backendStatus == SeedVr2BackendStatus::CANCELLED)
					return HighResPipeline::cancelledError(name(), payload.id);
				if(backendStatus == SeedVr2BackendStatus::FAILED)
				{
					return HighResPipeline::StageError{
						HighResPipeline::ErrorKind::FATAL,
						name(),
						payload.id,
						std::move(error),
					};
				}
				if(isCancelled(context, cancelled))
					return HighResPipeline::cancelledError(name(), payload.id);
				if(config.cache)
					config.cache->put(cacheKey, outputImage);
			}

			if(outputImage.width != expected.width
				|| outputImage.height != expected.height)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					payload.id,
					"SeedVR2 returned an unexpected output extent.",
				};
			}

			payload.frames.front().image = makeImageBuffer(
				std::move(outputImage.pixels),
				outputImage.width,
				outputImage.height
			);
			payload.frames.front().currentExtent = expected;
			payload.frames.front().nominalScale = outputScale;
			payload.attributes["seedVr2Backend"] =
				config.seedVr2Backend->name();
			if(config.seedVr2Backend->name() == "seedvr2-python"
				|| config.seedVr2Backend->name() == "kandinsky-python")
			{
				payload.attributes["alphaPrecomputedAtScale"] =
					std::to_string(outputScale);
			}
			context.progress.report(HighResPipeline::ProgressEvent{
				name(),
				payload.id,
				1,
				1,
			});
			return HighResPipeline::Result<HighResPipeline::AssetPayload>(
				std::move(payload)
			);
		}
	);
}

void SeedVr2Stage::closeInput()
{}

void SeedVr2Stage::cancel()
{
	cancelled.store(true, std::memory_order_release);
}

#if defined(HIGHRES_REALESRGAN_HAS_GFPGAN)
GfpganStage::GfpganStage(MvpConfig config)
	: config(std::move(config))
{}

std::string GfpganStage::name() const
{
	return "Reconstruct";
}

std::future<HighResPipeline::Result<HighResPipeline::AssetPayload>> GfpganStage::submit(
	HighResPipeline::AssetPayload payload,
	HighResPipeline::StageContext & context
)
{
	return std::async(
		std::launch::deferred,
		[this, payload = std::move(payload), &context]() mutable
			-> HighResPipeline::Result<HighResPipeline::AssetPayload>
		{
			if(isCancelled(context, cancelled))
				return HighResPipeline::cancelledError(name(), payload.id);
			if(payload.frames.size() != 1 || payload.frames.front().image == nullptr)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::UNSUPPORTED,
					name(),
					payload.id,
					"GFPGAN requires exactly one image frame.",
				};
			}
			if(config.faceRestorer == nullptr || !config.faceRestorer->isReady())
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					payload.id,
					"GFPGAN face restoration backend is not configured.",
				};
			}

			const HighResPipeline::ImageBuffer & image =
				*payload.frames.front().image;
			const uint32_t width = image.extent.width;
			const uint32_t height = image.extent.height;
			const auto * sourcePixels =
				static_cast<const unsigned char *>(image.pixels.get());
			if(sourcePixels == nullptr
				|| image.format != HighResPipeline::PixelFormat::RGBA8
				|| width == 0
				|| height == 0
				|| image.stride < width * 4)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					payload.id,
					"GFPGAN requires a non-empty RGBA8 image.",
				};
			}

			context.progress.report(HighResPipeline::ProgressEvent{
				name(),
				payload.id,
				0,
				1,
			});

			QImage sourceImage(
				const_cast<unsigned char *>(sourcePixels),
				static_cast<int>(width),
				static_cast<int>(height),
				static_cast<int>(image.stride),
				QImage::Format_RGBA8888
			);
			sourceImage = sourceImage.copy();
			if(sourceImage.isNull())
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					payload.id,
					"Failed to copy the image for GFPGAN face restoration.",
				};
			}

			QString restoreError;
			const GFPGANFaceRestorer::RestoreResult result =
				config.faceRestorer->restore(
					sourceImage,
					restoreError,
					[&context, this]()
					{
						return isCancelled(context, cancelled);
					}
				);
			if(result.image.isNull())
			{
				if(isCancelled(context, cancelled))
					return HighResPipeline::cancelledError(name(), payload.id);
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					payload.id,
					restoreError.isEmpty()
						? std::string("GFPGAN face restoration failed.")
						: restoreError.toStdString(),
				};
			}

			if(!result.applied)
			{
				payload.attributes["faceRestoration"] = "none";
				context.progress.report(HighResPipeline::ProgressEvent{
					name(),
					payload.id,
					1,
					1,
				});
				return HighResPipeline::Result<HighResPipeline::AssetPayload>(
					std::move(payload)
				);
			}

			QImage restored =
				result.image.convertToFormat(QImage::Format_RGBA8888);
			if(restored.isNull()
				|| restored.width() != static_cast<int>(width)
				|| restored.height() != static_cast<int>(height))
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					payload.id,
					"GFPGAN returned an unexpected image extent.",
				};
			}

			std::vector<unsigned char> output(
				static_cast<size_t>(width) * height * 4
			);
			for(uint32_t y = 0; y < height; ++y)
			{
				const unsigned char * restoredRow =
					restored.constScanLine(static_cast<int>(y));
				const unsigned char * originalRow =
					sourceImage.constScanLine(static_cast<int>(y));
				unsigned char * targetRow =
					output.data() + static_cast<size_t>(y) * width * 4;
				for(uint32_t x = 0; x < width; ++x)
				{
					std::memcpy(
						targetRow + static_cast<size_t>(x) * 4,
						restoredRow + static_cast<size_t>(x) * 4,
						4
					);
					targetRow[static_cast<size_t>(x) * 4 + 3] =
						originalRow[static_cast<size_t>(x) * 4 + 3];
				}
			}

			payload.frames.front().image = makeImageBuffer(
				std::move(output),
				width,
				height
			);
			payload.attributes["faceRestoration"] = "gfpgan";
			context.progress.report(HighResPipeline::ProgressEvent{
				name(),
				payload.id,
				1,
				1,
			});
			return HighResPipeline::Result<HighResPipeline::AssetPayload>(
				std::move(payload)
			);
		}
	);
}

void GfpganStage::closeInput()
{}

void GfpganStage::cancel()
{
	cancelled.store(true, std::memory_order_release);
}
#endif

DenoiseStage::DenoiseStage(MvpConfig config)
	: config(std::move(config))
{}

std::string DenoiseStage::name() const
{
	return "Postprocess";
}

std::future<HighResPipeline::Result<HighResPipeline::AssetPayload>> DenoiseStage::submit(
	HighResPipeline::AssetPayload payload,
	HighResPipeline::StageContext & context
)
{
	return std::async(
		std::launch::deferred,
		[this, payload = std::move(payload), &context]() mutable
			-> HighResPipeline::Result<HighResPipeline::AssetPayload>
		{
			if(isCancelled(context, cancelled))
				return HighResPipeline::cancelledError(name(), payload.id);
			if(payload.frames.size() != 1 || payload.frames.front().image == nullptr)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::UNSUPPORTED,
					name(),
					payload.id,
					"Denoise requires exactly one image frame.",
				};
			}

			const HighResPipeline::ImageBuffer & image = *payload.frames.front().image;
			const auto * source =
				static_cast<const unsigned char *>(image.pixels.get());
			if(source == nullptr
				|| image.format != HighResPipeline::PixelFormat::RGBA8
				|| image.extent.width == 0
				|| image.extent.height == 0)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					payload.id,
					"Denoise requires a non-empty RGBA8 image.",
				};
			}

			context.progress.report(HighResPipeline::ProgressEvent{
				name(),
				payload.id,
				0,
				1,
			});

			const int radius = std::clamp(
				config.denoiseRadius,
				0,
				maxDenoiseRadius
			);
			const float spatialSigma =
				config.denoiseSpatialSigma > 0.0f
					&& std::isfinite(config.denoiseSpatialSigma)
				? config.denoiseSpatialSigma
				: 1.8f;
			const float colorSigma =
				config.denoiseColorSigma > 0.0f
					&& std::isfinite(config.denoiseColorSigma)
				? config.denoiseColorSigma
				: 18.0f;
			std::array<
				std::array<float, maxDenoiseRadius * 2 + 1>,
				maxDenoiseRadius * 2 + 1
			>
				spatialWeights{};
			const float spatialScale = 2.0f * spatialSigma * spatialSigma;
			for(int dy = -radius; dy <= radius; ++dy)
			{
				for(int dx = -radius; dx <= radius; ++dx)
				{
					spatialWeights[
						dy + maxDenoiseRadius
					][
						dx + maxDenoiseRadius
					] =
						std::exp(
							-static_cast<float>(dx * dx + dy * dy)
							/ spatialScale
						);
				}
			}

			const auto & colorWeights = denoiseColorWeights(colorSigma);
			std::vector<unsigned char> output(
				static_cast<size_t>(image.extent.width)
					* image.extent.height
					* 4
			);
			const auto processRow = [
				&image,
				&source,
				&output,
				&spatialWeights,
				&colorWeights,
				radius
			](uint32_t y)
			{
				const size_t centerRow = static_cast<size_t>(y) * image.extent.width;
				for(uint32_t x = 0; x < image.extent.width; ++x)
				{
					const size_t centerIndex = (centerRow + x) * 4;
					const unsigned char * center = source + centerIndex;
					unsigned char * target = output.data() + centerIndex;
					const int centerAlpha = center[3];
					if(centerAlpha == 0)
					{
						target[0] = target[1] = target[2] = target[3] = 0;
						continue;
					}

					float weightedRed = 0.0f;
					float weightedGreen = 0.0f;
					float weightedBlue = 0.0f;
					float weightedAlpha = 0.0f;
					for(int dy = -radius; dy <= radius; ++dy)
					{
						const uint32_t neighborY = static_cast<uint32_t>(
							std::clamp(
								static_cast<int>(y) + dy,
								0,
								static_cast<int>(image.extent.height) - 1
							)
						);
						const size_t neighborRow =
							static_cast<size_t>(neighborY) * image.extent.width;
						for(int dx = -radius; dx <= radius; ++dx)
						{
							const uint32_t neighborX = static_cast<uint32_t>(
								std::clamp(
									static_cast<int>(x) + dx,
									0,
									static_cast<int>(image.extent.width) - 1
								)
							);
							const unsigned char * neighbor =
								source + (neighborRow + neighborX) * 4;
							const int neighborAlpha = neighbor[3];
							const int distance = squaredColorDistance(center, neighbor);
							const float weight =
								spatialWeights[
									dy + maxDenoiseRadius
								][
									dx + maxDenoiseRadius
								]
								* colorWeights[distance];

							weightedRed += neighbor[0] * neighborAlpha * weight;
							weightedGreen += neighbor[1] * neighborAlpha * weight;
							weightedBlue += neighbor[2] * neighborAlpha * weight;
							weightedAlpha += neighborAlpha * weight;
						}
					}

					if(weightedAlpha <= 0.0f)
					{
						target[0] = center[0];
						target[1] = center[1];
						target[2] = center[2];
						target[3] = center[3];
						continue;
					}

					target[0] = static_cast<unsigned char>(std::clamp(
						std::lround(weightedRed / weightedAlpha),
						0L,
						255L
					));
					target[1] = static_cast<unsigned char>(std::clamp(
						std::lround(weightedGreen / weightedAlpha),
						0L,
						255L
					));
					target[2] = static_cast<unsigned char>(std::clamp(
						std::lround(weightedBlue / weightedAlpha),
						0L,
						255L
					));
					target[3] = center[3];
				}
			};

			const uint32_t requestedThreads = std::clamp(
				std::thread::hardware_concurrency(),
				1u,
				8u
			);
			const uint32_t workerCount = std::min(
				requestedThreads,
				std::max<uint32_t>(1, image.extent.height)
			);
			std::atomic<uint32_t> nextRow = 0;
			std::atomic_bool rowCancelled = false;
			const auto worker = [&]()
			{
				while(!rowCancelled.load(std::memory_order_acquire))
				{
					const uint32_t y = nextRow.fetch_add(
						1,
						std::memory_order_relaxed
					);
					if(y >= image.extent.height)
						return;
					if(isCancelled(context, cancelled))
					{
						rowCancelled.store(true, std::memory_order_release);
						return;
					}
					processRow(y);
				}
			};

			if(workerCount == 1)
			{
				worker();
			}
			else
			{
				std::vector<std::thread> workers;
				workers.reserve(workerCount - 1);
				try
				{
					for(uint32_t index = 1; index < workerCount; ++index)
						workers.emplace_back(worker);
				}
				catch(...)
				{
					rowCancelled.store(true, std::memory_order_release);
					for(std::thread & thread : workers)
						thread.join();
					throw;
				}
				worker();
				for(std::thread & thread : workers)
					thread.join();
			}
			if(rowCancelled.load(std::memory_order_acquire))
				return HighResPipeline::cancelledError(name(), payload.id);

			payload.frames.front().image = makeImageBuffer(
				std::move(output),
				image.extent.width,
				image.extent.height
			);
			context.progress.report(HighResPipeline::ProgressEvent{
				name(),
				payload.id,
				1,
				1,
			});
			return HighResPipeline::Result<HighResPipeline::AssetPayload>(
				std::move(payload)
			);
		}
	);
}

void DenoiseStage::closeInput()
{}

void DenoiseStage::cancel()
{
	cancelled.store(true, std::memory_order_release);
}

void applyEdgeFeatherRegions(
	DecodedImage & image,
	int scale,
	const ManifestEdgeFeather & edgeFeather
)
{
	if(image.width == 0 || image.height == 0
		|| scale < 1
		|| edgeFeather.empty()
		|| image.pixels.size()
			!= static_cast<size_t>(image.width) * image.height * 4)
	{
		return;
	}

	const uint32_t width = image.width;
	const uint32_t height = image.height;
	const size_t pixelCount = static_cast<size_t>(width) * height;
	std::vector<uint8_t> regionMask(pixelCount, 0);
	const double scaleD = static_cast<double>(scale);
	for(const ManifestRefineContour & contour : edgeFeather.contours)
	{
		if(contour.include)
			rasterizePolygon(contour.points, scaleD, width, height, 1, regionMask);
	}
	for(const ManifestRefineContour & contour : edgeFeather.contours)
	{
		if(!contour.include)
			rasterizePolygon(contour.points, scaleD, width, height, 0, regionMask);
	}

	bool anyRegionPixel = false;
	for(const uint8_t value : regionMask)
	{
		if(value != 0)
		{
			anyRegionPixel = true;
			break;
		}
	}
	if(!anyRegionPixel)
		return;

	std::vector<float> regionWeight(pixelCount, 0.0f);
	for(size_t i = 0; i < pixelCount; ++i)
		regionWeight[i] = regionMask[i] != 0 ? 1.0f : 0.0f;
	const int blurRadius = std::max(1, scale / 2);
	boxBlurSeparable(regionWeight, width, height, blurRadius);
	boxBlurSeparable(regionWeight, width, height, blurRadius);

	// Distance from outside the sprite (alpha == 0 or just beyond the 4 image borders).
	constexpr float outsideDistance = 1e9f;
	constexpr float diagonal = 1.41421356f;
	std::vector<float> distance(pixelCount, outsideDistance);
	for(uint32_t y = 0; y < height; ++y)
	{
		const size_t rowOffset = static_cast<size_t>(y) * width;
		const bool onBorderY = (y == 0 || y + 1 == height);
		for(uint32_t x = 0; x < width; ++x)
		{
			const size_t idx = rowOffset + x;
			if(image.pixels[idx * 4 + 3] == 0)
				distance[idx] = 0.0f;
			else if(onBorderY || x == 0 || x + 1 == width)
				distance[idx] = 1.0f;
		}
	}
	for(uint32_t y = 0; y < height; ++y)
	{
		const size_t rowOffset = static_cast<size_t>(y) * width;
		for(uint32_t x = 0; x < width; ++x)
		{
			const size_t idx = rowOffset + x;
			float best = distance[idx];
			if(best == 0.0f)
				continue;
			if(x > 0)
				best = std::min(best, distance[idx - 1] + 1.0f);
			if(y > 0)
			{
				const size_t prevRow = idx - width;
				best = std::min(best, distance[prevRow] + 1.0f);
				if(x > 0)
					best = std::min(best, distance[prevRow - 1] + diagonal);
				if(x + 1 < width)
					best = std::min(best, distance[prevRow + 1] + diagonal);
			}
			distance[idx] = best;
		}
	}
	for(uint32_t y = height; y-- > 0;)
	{
		const size_t rowOffset = static_cast<size_t>(y) * width;
		for(uint32_t x = width; x-- > 0;)
		{
			const size_t idx = rowOffset + x;
			float best = distance[idx];
			if(best == 0.0f)
				continue;
			if(x + 1 < width)
				best = std::min(best, distance[idx + 1] + 1.0f);
			if(y + 1 < height)
			{
				const size_t nextRow = idx + width;
				best = std::min(best, distance[nextRow] + 1.0f);
				if(x > 0)
					best = std::min(best, distance[nextRow - 1] + diagonal);
				if(x + 1 < width)
					best = std::min(best, distance[nextRow + 1] + diagonal);
			}
			distance[idx] = best;
		}
	}

	const float widthPx = static_cast<float>(
		std::max(1.0, std::clamp(edgeFeather.width, 0.5, 32.0) * scaleD)
	);
	for(size_t idx = 0; idx < pixelCount; ++idx)
	{
		const unsigned char alpha = image.pixels[idx * 4 + 3];
		if(alpha == 0)
			continue;
		const float weight = regionWeight[idx];
		if(weight <= 0.0f)
			continue;
		const float distFactor = std::clamp(
			(distance[idx] - 0.5f) / widthPx,
			0.0f,
			1.0f
		);
		const float factor = 1.0f - weight * (1.0f - distFactor);
		if(factor < 1.0f)
		{
			image.pixels[idx * 4 + 3] = static_cast<unsigned char>(std::clamp(
				std::lround(static_cast<double>(alpha) * factor),
				0L,
				255L
			));
		}
	}
}

FinalizeScaleStage::FinalizeScaleStage(MvpConfig config)
	: config(std::move(config))
{}

std::string FinalizeScaleStage::name() const
{
	return "Downscale";
}

std::future<HighResPipeline::Result<HighResPipeline::ScaledAsset>> FinalizeScaleStage::submit(
	HighResPipeline::AssetPayload payload,
	HighResPipeline::StageContext & context
)
{
	return std::async(
		std::launch::deferred,
		[this, payload = std::move(payload), &context]() mutable -> HighResPipeline::Result<HighResPipeline::ScaledAsset>
		{
			if(isCancelled(context, cancelled))
				return HighResPipeline::cancelledError(name(), payload.id);

			if(payload.frames.size() != 1)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::UNSUPPORTED,
					name(),
					payload.id,
					"Scale finalization requires exactly one image frame.",
				};
			}
			if(payload.frames.front().image == nullptr)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					payload.id,
					"Scale finalization requires an image payload.",
				};
			}

			const HighResPipeline::ImageBuffer & sourceBuffer =
				*payload.frames.front().image;
			const auto * pixels =
				static_cast<const unsigned char *>(sourceBuffer.pixels.get());
			if(pixels == nullptr
				|| sourceBuffer.format != HighResPipeline::PixelFormat::RGBA8)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					payload.id,
					"Scale finalization requires an RGBA8 image.",
				};
			}

			DecodedImage source;
			source.width = sourceBuffer.extent.width;
			source.height = sourceBuffer.extent.height;
			source.pixels.assign(
				pixels,
				pixels + static_cast<size_t>(sourceBuffer.extent.width)
					* sourceBuffer.extent.height * 4
			);
			const HighResPipeline::Extent targetExtent = HighResPipeline::scaledExtent(
				payload.frames.front().sourceExtent,
				payload.targetScale
			);
			DecodedImage target;
			std::string error;
			if(source.width == targetExtent.width
				&& source.height == targetExtent.height)
			{
				target = std::move(source);
			}
			else if(!resizeArea(
						source,
						targetExtent.width,
						targetExtent.height,
						target,
						error
					))
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					payload.id,
					std::move(error),
				};
			}
			const auto precomputedAlphaIt =
				payload.attributes.find("alphaPrecomputedAtScale");
			const bool skipMaskResample =
				source.width == targetExtent.width
				&& source.height == targetExtent.height
				&& precomputedAlphaIt != payload.attributes.end()
				&& precomputedAlphaIt->second == std::to_string(payload.targetScale);
			DecodedImage sourceMask;
			if(payload.frames.front().mask != nullptr && !skipMaskResample)
			{
				const HighResPipeline::ImageBuffer & mask =
					*payload.frames.front().mask;
				const auto * maskPixels =
					static_cast<const unsigned char *>(mask.pixels.get());
				sourceMask.width = mask.extent.width;
				sourceMask.height = mask.extent.height;
				sourceMask.pixels.assign(
					maskPixels,
					maskPixels
						+ static_cast<size_t>(mask.extent.width)
							* mask.extent.height * 4
				);
				std::vector<unsigned char> alpha;
				if(!resizeMaskAlpha(
					sourceMask,
					target.width,
					target.height,
					alpha,
					error
				))
				{
					return HighResPipeline::StageError{
						HighResPipeline::ErrorKind::FATAL,
						name(),
						payload.id,
						std::move(error),
					};
				}
				for(uint32_t y = 0; y < target.height; ++y)
				{
					for(uint32_t x = 0; x < target.width; ++x)
					{
						const size_t index = static_cast<size_t>(y) * target.width + x;
						target.pixels[index * 4 + 3] = alpha[index];
					}
				}
			}
			if(config.edgeFeather.has_value() && !config.edgeFeather->empty())
			{
				applyEdgeFeatherRegions(
					target,
					std::max(1, payload.targetScale),
					*config.edgeFeather
				);
			}
			if(isCancelled(context, cancelled))
				return HighResPipeline::cancelledError(name(), payload.id);

			const auto scaledImage = makeImageBuffer(
				std::move(target.pixels),
				target.width,
				target.height
			);

			HighResPipeline::ScaledAsset output;
			output.id = payload.id;
			output.kind = payload.kind;
			output.attributes = payload.attributes;
			for(const HighResPipeline::FrameData & frame : payload.frames)
			{
				output.frames.push_back(HighResPipeline::ScaledFrame{
					payload.targetScale,
					scaledImage,
					frame.mask,
				});
			}

			context.progress.report(HighResPipeline::ProgressEvent{
				name(),
				output.id,
				1,
				1,
			});
			return HighResPipeline::Result<HighResPipeline::ScaledAsset>(std::move(output));
		}
	);
}

void FinalizeScaleStage::closeInput()
{}

void FinalizeScaleStage::cancel()
{
	cancelled.store(true, std::memory_order_release);
}

PngEncodeStage::PngEncodeStage(MvpConfig config)
	: config(std::move(config))
{}

std::string PngEncodeStage::name() const
{
	return "Encode";
}

std::future<HighResPipeline::Result<HighResPipeline::EncodedAsset>> PngEncodeStage::submit(
	HighResPipeline::ScaledAsset input,
	HighResPipeline::StageContext & context
)
{
	return std::async(
		std::launch::deferred,
		[this, input = std::move(input), &context]() mutable -> HighResPipeline::Result<HighResPipeline::EncodedAsset>
		{
			if(isCancelled(context, cancelled))
				return HighResPipeline::cancelledError(name(), input.id);
			if(input.frames.size() != 1 || input.frames.front().image == nullptr)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					input.id,
					"PNG encoding requires exactly one image frame.",
				};
			}

			const HighResPipeline::ImageBuffer & image = *input.frames.front().image;
			if(image.pixels == nullptr || image.format != HighResPipeline::PixelFormat::RGBA8)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::UNSUPPORTED,
					name(),
					input.id,
					"PNG encoding requires an RGBA8 image.",
				};
			}

			int quantizationBits = 8;
			if(const auto bits = input.attributes.find("quantizationBits");
				bits != input.attributes.end())
			{
				try
				{
					quantizationBits = std::stoi(bits->second);
				}
				catch(const std::exception &)
				{
					quantizationBits = 8;
				}
			}
			// Source-depth quantization reintroduces tile tone drift after xBRZ color blending.
			if(config.terrainTile)
				quantizationBits = 8;

			const auto * pixelData =
				static_cast<const unsigned char *>(image.pixels.get());
			std::vector<unsigned char> pixels(
				pixelData,
				pixelData + static_cast<size_t>(image.extent.width)
					* image.extent.height
					* 4
			);
			std::vector<unsigned char> pngBytes;
			std::string error;
			if(!encodePng(
				pixels,
				image.extent.width,
				image.extent.height,
				quantizationBits,
				pngBytes,
				error))
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					input.id,
					std::move(error),
				};
			}

			HighResPipeline::EncodedArtifact artifact;
			artifact.relativePath = wideToUtf8(config.outputPath.filename().wstring());
			artifact.kind = "png";
			artifact.bytes.resize(pngBytes.size());
			std::memcpy(artifact.bytes.data(), pngBytes.data(), pngBytes.size());

			HighResPipeline::EncodedAsset output;
			output.id = input.id;
			output.artifacts.push_back(std::move(artifact));

			context.progress.report(HighResPipeline::ProgressEvent{
				name(),
				output.id,
				1,
				1,
			});
			return HighResPipeline::Result<HighResPipeline::EncodedAsset>(std::move(output));
		}
	);
}

void PngEncodeStage::closeInput()
{}

void PngEncodeStage::cancel()
{
	cancelled.store(true, std::memory_order_release);
}

FileCommitStage::FileCommitStage(MvpConfig config)
	: config(std::move(config))
{}

std::string FileCommitStage::name() const
{
	return "Commit";
}

std::future<HighResPipeline::Result<HighResPipeline::CommittedAsset>> FileCommitStage::submit(
	HighResPipeline::EncodedAsset input,
	HighResPipeline::StageContext & context
)
{
	return std::async(
		std::launch::deferred,
		[this, input = std::move(input), &context]() mutable -> HighResPipeline::Result<HighResPipeline::CommittedAsset>
		{
			if(isCancelled(context, cancelled))
				return HighResPipeline::cancelledError(name(), input.id);
			if(input.artifacts.size() != 1 || input.artifacts.front().bytes.empty())
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					input.id,
					"File commit requires exactly one non-empty artifact.",
				};
			}

			std::error_code errorCode;
			std::filesystem::create_directories(config.outputPath.parent_path(), errorCode);
			if(errorCode)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					input.id,
					"Failed to create the output directory.",
				};
			}

			const std::filesystem::path temporaryPath = config.outputPath.wstring() + L".commit.tmp";
			std::filesystem::remove(temporaryPath, errorCode);

			std::ofstream output(temporaryPath, std::ios::binary | std::ios::trunc);
			if(!output)
			{
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					input.id,
					"Failed to open the temporary output file.",
				};
			}

			const HighResPipeline::EncodedArtifact & artifact = input.artifacts.front();
			output.write(
				reinterpret_cast<const char *>(artifact.bytes.data()),
				static_cast<std::streamsize>(artifact.bytes.size())
			);
			output.flush();
			output.close();
			if(!output)
			{
				std::filesystem::remove(temporaryPath, errorCode);
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					input.id,
					"Failed to write the temporary output file.",
				};
			}

			DWORD moveError = ERROR_SUCCESS;
			bool moved = false;
			for(int attempt = 0; attempt < 20; ++attempt)
			{
				moved = MoveFileExW(
					temporaryPath.c_str(),
					config.outputPath.c_str(),
					MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH
				);
				if(moved)
					break;

				moveError = GetLastError();
				if(moveError != ERROR_ACCESS_DENIED
					&& moveError != ERROR_SHARING_VIOLATION
					&& moveError != ERROR_LOCK_VIOLATION)
				{
					break;
				}
				Sleep(25);
			}
			if(!moved)
			{
				std::filesystem::remove(temporaryPath, errorCode);
				const std::string windowsError = std::system_category().message(
					static_cast<int>(moveError)
				);
				return HighResPipeline::StageError{
					HighResPipeline::ErrorKind::FATAL,
					name(),
					input.id,
					"Failed to commit the output file ("
						+ std::to_string(moveError)
						+ "): "
						+ windowsError,
				};
			}

			HighResPipeline::CommittedAsset outputAsset;
			outputAsset.id = input.id;
			outputAsset.paths.push_back(wideToUtf8(config.outputPath.wstring()));
			context.progress.report(HighResPipeline::ProgressEvent{
				name(),
				outputAsset.id,
				1,
				1,
			});
			return HighResPipeline::Result<HighResPipeline::CommittedAsset>(std::move(outputAsset));
		}
	);
}

void FileCommitStage::closeInput()
{}

void FileCommitStage::cancel()
{
	cancelled.store(true, std::memory_order_release);
}
}
