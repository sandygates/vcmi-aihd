/*
 * MappingProcessor.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "MappingProcessor.h"
#include "../../core/composition/H3ShadowCore.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <stdexcept>
#include <utility>

namespace HighResMvp
{
namespace
{
DecodedImage & requireLayer(
	std::map<std::string, DecodedImage> & layers,
	const std::string & role
)
{
	auto layer = layers.find(role);
	if(layer == layers.end())
		throw std::invalid_argument("Unknown mapping layer '" + role + "'.");
	return layer->second;
}

int scaledGeometry(double value, int scale)
{
	if(value == 0.0)
		return 0;
	const double result = value * static_cast<double>(std::max(1, scale));
	if(!std::isfinite(result)
		|| result > static_cast<double>(std::numeric_limits<int>::max())
		|| result < static_cast<double>(std::numeric_limits<int>::min()))
		throw std::invalid_argument("Scaled mapping geometry is out of range.");
	return static_cast<int>(std::lround(result));
}

bool applyContourMask(
	const DecodedImage & source,
	const ManifestMappingOperation & operation,
	DecodedImage & target,
	std::string & error
)
{
	if(source.width == 0 || source.height == 0
		|| source.pixels.size() != static_cast<size_t>(source.width) * source.height * 4)
	{
		error = "Cannot apply a contour mask to an invalid image.";
		return false;
	}
	if(operation.sourceWidth <= 0 || operation.sourceHeight <= 0)
	{
		error = "Contour mask source dimensions must be positive.";
		return false;
	}

	std::vector<unsigned char> mask(
		static_cast<size_t>(source.width) * source.height,
		0
	);
	const auto rasterize = [&](
		const ManifestMappingContour & contour,
		unsigned char value,
		bool toggle
	)
	{
		if(contour.points.size() < 3)
			return;

		std::vector<std::pair<double, double>> points;
		points.reserve(contour.points.size());
		double minimumX = static_cast<double>(source.width);
		double maximumX = 0.0;
		double minimumY = static_cast<double>(source.height);
		double maximumY = 0.0;
		for(const ManifestMappingContourPoint & point : contour.points)
		{
			const double x =
				point.x * source.width / operation.sourceWidth;
			const double y =
				point.y * source.height / operation.sourceHeight;
			points.emplace_back(x, y);
			minimumX = std::min(minimumX, x);
			maximumX = std::max(maximumX, x);
			minimumY = std::min(minimumY, y);
			maximumY = std::max(maximumY, y);
		}

		const int firstY = std::clamp(
			static_cast<int>(std::floor(minimumY)),
			0,
			static_cast<int>(source.height) - 1
		);
		const int lastY = std::clamp(
			static_cast<int>(std::ceil(maximumY)),
			0,
			static_cast<int>(source.height) - 1
		);
		const int firstX = std::clamp(
			static_cast<int>(std::floor(minimumX)),
			0,
			static_cast<int>(source.width) - 1
		);
		const int lastX = std::clamp(
			static_cast<int>(std::ceil(maximumX)),
			0,
			static_cast<int>(source.width) - 1
		);
		std::vector<double> intersections;
		for(int y = firstY; y <= lastY; ++y)
		{
			const double scanY = y + 0.5;
			intersections.clear();
			for(size_t index = 0; index < points.size(); ++index)
			{
				const auto & first = points[index];
				const auto & second = points[(index + 1) % points.size()];
				if((first.second > scanY) == (second.second > scanY))
					continue;
				const double x = first.first
					+ (scanY - first.second)
						* (second.first - first.first)
						/ (second.second - first.second);
				intersections.push_back(x);
			}
			std::sort(intersections.begin(), intersections.end());
			for(size_t index = 0; index + 1 < intersections.size(); index += 2)
			{
				const int startX = std::clamp(
					static_cast<int>(std::ceil(intersections[index] - 0.5)),
					firstX,
					lastX
				);
				const int endX = std::clamp(
					static_cast<int>(std::floor(intersections[index + 1] - 0.5)),
					firstX,
					lastX
				);
				for(int x = startX; x <= endX; ++x)
				{
					unsigned char & pixel =
						mask[static_cast<size_t>(y) * source.width + x];
					pixel = toggle
						? (pixel == 0 ? value : 0)
						: value;
				}
			}
		}
	};

	for(const ManifestMappingContour & contour : operation.contours)
	{
		if(contour.include)
			rasterize(contour, 255, true);
	}
	for(const ManifestMappingContour & contour : operation.contours)
	{
		if(!contour.include)
			rasterize(contour, 0, false);
	}

	target = source;
	for(size_t index = 0; index < mask.size(); ++index)
	{
		target.pixels[index * 4 + 3] = std::min(
			target.pixels[index * 4 + 3],
			mask[index]
		);
	}
	return true;
}

bool reconstructCleanBackground(
	const DecodedImage & base,
	const MappingAnimation * animation,
	DecodedImage & output,
	std::string & error
)
{
	if(base.width == 0 || base.height == 0
		|| base.pixels.size() != static_cast<size_t>(base.width) * base.height * 4)
	{
		error = "Cannot reconstruct background from an invalid image.";
		return false;
	}

	const int width = static_cast<int>(base.width);
	const int height = static_cast<int>(base.height);
	if(width < 8 || height < 8)
	{
		output = base;
		return true;
	}

	std::vector<const DecodedImage *> candidateFrames;
	candidateFrames.push_back(&base);
	if(animation != nullptr)
	{
		for(const auto & [frameKey, layer] : *animation)
		{
			(void)frameKey;
			const DecodedImage & frame = layer.image;
			if(frame.width != base.width || frame.height != base.height
				|| frame.pixels.size() != base.pixels.size())
				continue;
			const bool duplicate = std::any_of(
				candidateFrames.begin(),
				candidateFrames.end(),
				[&frame](const DecodedImage * existing)
				{
					return existing->pixels == frame.pixels;
				}
			);
			if(duplicate)
				continue;

			// Combine only frames that share the target perimeter palette.
			std::vector<double> perimeterDiffs;
			perimeterDiffs.reserve(static_cast<size_t>(width + height) * 2);
			const auto samplePerimeterDiff =
				[&base, &frame, width, &perimeterDiffs](int x, int y)
			{
				const size_t offset =
					(static_cast<size_t>(y) * width + x) * 4;
				const double diff = (
					std::abs(static_cast<int>(base.pixels[offset + 0])
						- static_cast<int>(frame.pixels[offset + 0]))
					+ std::abs(static_cast<int>(base.pixels[offset + 1])
						- static_cast<int>(frame.pixels[offset + 1]))
					+ std::abs(static_cast<int>(base.pixels[offset + 2])
						- static_cast<int>(frame.pixels[offset + 2]))
				) / 3.0;
				perimeterDiffs.push_back(diff);
			};
			for(int x = 0; x < width; ++x)
			{
				samplePerimeterDiff(x, 0);
				samplePerimeterDiff(x, height - 1);
			}
			for(int y = 1; y < height - 1; ++y)
			{
				samplePerimeterDiff(0, y);
				samplePerimeterDiff(width - 1, y);
			}
			if(!perimeterDiffs.empty())
			{
				std::sort(perimeterDiffs.begin(), perimeterDiffs.end());
				if(perimeterDiffs[perimeterDiffs.size() / 2] <= 18.0)
					candidateFrames.push_back(&frame);
			}
		}
	}

	const bool preserveBorder = std::min(width, height) >= 24;
	const int inset = preserveBorder ? 1 : 0;
	const int ringDepth = std::clamp(std::min(width, height) / 10, 2, 6);
	std::array<std::vector<int>, 3> ringSamples;
	std::vector<int> ringRgSamples;
	std::vector<int> ringBgSamples;
	for(const DecodedImage * frame : candidateFrames)
	{
		for(int y = inset; y < height - inset; ++y)
		{
			for(int x = inset; x < width - inset; ++x)
			{
				if(y >= inset + ringDepth
					&& y < height - inset - ringDepth
					&& x >= inset + ringDepth
					&& x < width - inset - ringDepth)
				{
					continue;
				}
				const size_t offset =
					(static_cast<size_t>(y) * width + x) * 4;
				const int r = frame->pixels[offset + 0];
				const int g = frame->pixels[offset + 1];
				const int b = frame->pixels[offset + 2];
				ringSamples[0].push_back(r);
				ringSamples[1].push_back(g);
				ringSamples[2].push_back(b);
				ringRgSamples.push_back(r - g);
				ringBgSamples.push_back(b - g);
			}
		}
	}
	if(ringSamples[0].empty())
	{
		output = base;
		return true;
	}

	const auto medianAndMad =
		[](std::vector<int> & samples) -> std::pair<double, double>
	{
		std::sort(samples.begin(), samples.end());
		const int median = samples[samples.size() / 2];
		std::vector<int> deviations;
		deviations.reserve(samples.size());
		for(const int value : samples)
			deviations.push_back(std::abs(value - median));
		std::sort(deviations.begin(), deviations.end());
		return {
			static_cast<double>(median),
			static_cast<double>(deviations[deviations.size() / 2]),
		};
	};

	std::array<double, 3> bgMedian{};
	std::array<double, 3> bgStd{};
	for(int c = 0; c < 3; ++c)
	{
		const auto [median, mad] = medianAndMad(ringSamples[c]);
		bgMedian[c] = median;
		bgStd[c] = std::max(mad * 1.4826, 7.0);
	}
	const auto [rgMedian, rgMad] = medianAndMad(ringRgSamples);
	const auto [bgDiffMedian, bgDiffMad] = medianAndMad(ringBgSamples);
	const double rgTolerance = std::max(rgMad * 3.5, 18.0);
	const double bgDiffTolerance = std::max(bgDiffMad * 3.5, 18.0);
	const double bgChroma = std::max({
		std::abs(bgMedian[0] - bgMedian[1]),
		std::abs(bgMedian[1] - bgMedian[2]),
		std::abs(bgMedian[0] - bgMedian[2]),
	});
	const bool neutralBackground = bgChroma < 14.0;

	DecodedImage clean = base;
	const size_t pixelCount = static_cast<size_t>(width) * height;
	std::vector<unsigned char> known(pixelCount, 0);
	std::vector<int> queue;
	queue.reserve(pixelCount);

	const int minimumAgreement = candidateFrames.size() >= 3 ? 2 : 1;
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			const size_t idx = static_cast<size_t>(y) * width + x;
			if(preserveBorder
				&& (y == 0 || y == height - 1 || x == 0 || x == width - 1))
			{
				known[idx] = 1;
				queue.push_back(static_cast<int>(idx));
				continue;
			}

			std::vector<std::array<int, 3>> valid;
			valid.reserve(candidateFrames.size());
			for(const DecodedImage * frame : candidateFrames)
			{
				const size_t offset = idx * 4;
				const int r = frame->pixels[offset + 0];
				const int g = frame->pixels[offset + 1];
				const int b = frame->pixels[offset + 2];
				double z2 = 0.0;
				for(int c = 0; c < 3; ++c)
				{
					const double d =
						(frame->pixels[offset + c] - bgMedian[c])
						/ (bgStd[c] * 1.8);
					z2 += d * d;
				}
				const double chroma = std::max({
					std::abs(r - g),
					std::abs(g - b),
					std::abs(r - b),
				});
				const bool hueOk =
					std::abs((r - g) - rgMedian) <= rgTolerance
					&& std::abs((b - g) - bgDiffMedian) <= bgDiffTolerance;
				if(z2 <= 3.6 && hueOk && (!neutralBackground || chroma <= 16.0))
					valid.push_back({r, g, b});
			}
			if(static_cast<int>(valid.size()) >= minimumAgreement)
			{
				std::vector<std::array<int, 3>> bestCluster;
				for(const auto & anchor : valid)
				{
					std::vector<std::array<int, 3>> cluster;
					for(const auto & candidate : valid)
					{
						const int maxDiff = std::max({
							std::abs(anchor[0] - candidate[0]),
							std::abs(anchor[1] - candidate[1]),
							std::abs(anchor[2] - candidate[2]),
						});
						if(maxDiff <= 12)
							cluster.push_back(candidate);
					}
					if(cluster.size() > bestCluster.size())
						bestCluster = std::move(cluster);
				}
				if(static_cast<int>(bestCluster.size()) >= minimumAgreement)
				{
					const size_t offset = idx * 4;
					for(int c = 0; c < 3; ++c)
					{
						std::vector<int> values;
						values.reserve(bestCluster.size());
						for(const auto & sample : bestCluster)
							values.push_back(sample[c]);
						std::sort(values.begin(), values.end());
						clean.pixels[offset + c] = static_cast<unsigned char>(
							values[values.size() / 2]
						);
					}
					clean.pixels[offset + 3] = 255;
					known[idx] = 1;
					queue.push_back(static_cast<int>(idx));
				}
			}
		}
	}

	static constexpr std::array<std::pair<int, int>, 4> offsets{
		std::pair{-1, 0},
		std::pair{1, 0},
		std::pair{0, -1},
		std::pair{0, 1},
	};
	for(size_t head = 0; head < queue.size(); ++head)
	{
		const int idx = queue[head];
		const int x = idx % width;
		const int y = idx / width;
		for(const auto & [dx, dy] : offsets)
		{
			const int nx = x + dx;
			const int ny = y + dy;
			if(nx < 0 || ny < 0 || nx >= width || ny >= height)
				continue;
			const size_t nidx = static_cast<size_t>(ny) * width + nx;
			if(known[nidx])
				continue;

			int sum[3]{0, 0, 0};
			int count = 0;
			for(const auto & [bx, by] : offsets)
			{
				const int kx = nx + bx;
				const int ky = ny + by;
				if(kx < 0 || ky < 0 || kx >= width || ky >= height)
					continue;
				const size_t kidx = static_cast<size_t>(ky) * width + kx;
				if(!known[kidx])
					continue;
				const size_t koffset = kidx * 4;
				for(int c = 0; c < 3; ++c)
					sum[c] += clean.pixels[koffset + c];
				++count;
			}
			if(count == 0)
				continue;

			const size_t noffset = nidx * 4;
			for(int c = 0; c < 3; ++c)
				clean.pixels[noffset + c] =
					static_cast<unsigned char>(sum[c] / count);
			clean.pixels[noffset + 3] = 255;
			known[nidx] = 1;
			queue.push_back(static_cast<int>(nidx));
		}
	}
	output = std::move(clean);
	return true;
}
}

bool processMappingLayers(
	const ManifestMapping & mapping,
	std::vector<MappingLayer> layers,
	DecodedImage & output,
	std::string & error,
	int outputScale
)
{
	return processMappingLayers(
		mapping,
		std::move(layers),
		output,
		error,
		outputScale,
		nullptr
	);
}

bool processMappingLayers(
	const ManifestMapping & mapping,
	std::vector<MappingLayer> layers,
	DecodedImage & output,
	std::string & error,
	int outputScale,
	const MappingExecutionContext * executionContext
)
{
	if(layers.empty())
	{
		error = "A mapping requires at least one source layer.";
		return false;
	}

	try
	{
		std::map<std::string, DecodedImage> images;
		std::map<std::string, int> layerScales;
		std::map<std::string, bool> rawSourceLayers;
		std::vector<std::string> order;
		for(MappingLayer & layer : layers)
		{
			const std::string role = layer.role;
			if(!images.emplace(role, std::move(layer.image)).second)
			{
				error = "Mapping source role '" + role + "' is duplicated.";
				return false;
			}
			layerScales[role] = 1;
			rawSourceLayers[role] = true;
			order.push_back(role);
		}

		std::string currentRole = order.front();
		if(images.contains("background"))
			currentRole = "background";
		if(!mapping.operations.empty())
		{
			for(const ManifestMappingOperation & operation : mapping.operations)
			{
				const std::string inputRole =
					operation.input.empty() ? currentRole : operation.input;
				const std::string outputRole =
					operation.output.empty() ? inputRole : operation.output;
				const auto writeOutputLayer = [&](DecodedImage && image, int nextScale)
				{
					images[outputRole] = std::move(image);
					layerScales[outputRole] = std::max(1, nextScale);
					rawSourceLayers[outputRole] = false;
					if(!operation.output.empty())
						currentRole = outputRole;
				};
				const int geometryScale = operation.scaleWithOutput
					? std::max(1, outputScale)
					: 1;
				if(operation.type != "blank"
					&& inputRole == "mask"
					&& !normalizeMask(
						requireLayer(images, inputRole),
						error
					))
					return false;
				DecodedImage transformed;
				if(operation.type == "blank")
				{
					const std::string blankRole = !operation.output.empty()
						? operation.output
						: (!operation.input.empty() ? operation.input : std::string("background"));
					const uint32_t canvasWidth = static_cast<uint32_t>(
						std::max(1, scaledGeometry(operation.width, geometryScale))
					);
					const uint32_t canvasHeight = static_cast<uint32_t>(
						std::max(1, scaledGeometry(operation.height, geometryScale))
					);
					transformed.width = canvasWidth;
					transformed.height = canvasHeight;
					transformed.quantizationBits = 0;
					transformed.pixels.assign(
						static_cast<size_t>(canvasWidth) * canvasHeight * 4,
						0
					);
					images[blankRole] = std::move(transformed);
					layerScales[blankRole] = 1;
					rawSourceLayers[blankRole] = false;
					currentRole = blankRole;
				}
				else if(operation.type == "upscale")
				{
					const DecodedImage & sourceLayer =
						requireLayer(images, inputRole);
					const int inputScale = std::max(1, layerScales[inputRole]);
					bool reusedGeneratedSource = false;
					if(inputScale == 1
						&& rawSourceLayers[inputRole]
						&& executionContext != nullptr
						&& executionContext->loadGeneratedSource)
					{
						std::string ignoredError;
						int loadedScale = 0;
						DecodedImage loaded;
						if(executionContext->loadGeneratedSource(
							inputRole,
							loadedScale,
							loaded,
							ignoredError
						)
							&& loadedScale > 0
							&& loaded.width
								== sourceLayer.width
									* static_cast<uint32_t>(loadedScale)
							&& loaded.height
								== sourceLayer.height
									* static_cast<uint32_t>(loadedScale)
							&& loaded.pixels.size()
								== static_cast<size_t>(loaded.width)
									* loaded.height
									* 4)
						{
							writeOutputLayer(std::move(loaded), loadedScale);
							reusedGeneratedSource = true;
						}
					}
					if(reusedGeneratedSource)
					{
						// Reused existing generated high-resolution source layer.
					}
					else if(executionContext != nullptr && executionContext->upscaleX4)
					{
						if(!executionContext->upscaleX4(
							sourceLayer,
							transformed,
							error
						))
							return false;
						const int factor =
							sourceLayer.width > 0
							&& transformed.width >= sourceLayer.width
							&& transformed.width % sourceLayer.width == 0
								? static_cast<int>(
									transformed.width / sourceLayer.width
								)
								: 4;
						writeOutputLayer(
							std::move(transformed),
							inputScale * std::max(1, factor)
						);
					}
					else if(outputRole != inputRole)
					{
						DecodedImage copy = sourceLayer;
						writeOutputLayer(std::move(copy), inputScale);
					}
				}
				else if(operation.type == "clean-background")
				{
					MappingAnimationPtr animation;
					if(executionContext != nullptr
						&& executionContext->loadAnimation)
					{
						std::string animError;
						executionContext->loadAnimation(
							inputRole,
							animation,
							animError
						);
					}
					if(!reconstructCleanBackground(
						requireLayer(images, inputRole),
						animation.get(),
						transformed,
						error
					))
						return false;
					writeOutputLayer(std::move(transformed), layerScales[inputRole]);
				}
				else if(operation.type == "crop" || operation.type == "crop-upscaled")
				{
					const int cropScale = operation.scaleWithOutput
						? std::max(1, outputScale)
						: std::max(1, layerScales[inputRole]);
					if(!cropImage(
						requireLayer(images, inputRole),
						scaledGeometry(operation.x, cropScale),
						scaledGeometry(operation.y, cropScale),
						static_cast<uint32_t>(
							std::max(1, scaledGeometry(operation.width, cropScale))
						),
						static_cast<uint32_t>(
							std::max(1, scaledGeometry(operation.height, cropScale))
						),
						transformed,
						error
					))
						return false;
					writeOutputLayer(std::move(transformed), layerScales[inputRole]);
				}
				else if(operation.type == "resize")
				{
					if(!resizeArea(
						requireLayer(images, inputRole),
						static_cast<uint32_t>(
							std::max(1, scaledGeometry(operation.width, geometryScale))
						),
						static_cast<uint32_t>(
							std::max(1, scaledGeometry(operation.height, geometryScale))
						),
						transformed,
						error
					))
						return false;
					writeOutputLayer(std::move(transformed), 1);
				}
				else if(operation.type == "fit")
				{
					if(!fitImage(
						requireLayer(images, inputRole),
						static_cast<uint32_t>(
							std::max(1, scaledGeometry(operation.width, geometryScale))
						),
						static_cast<uint32_t>(
							std::max(1, scaledGeometry(operation.height, geometryScale))
						),
						operation.fit,
						transformed,
						error
					))
						return false;
					writeOutputLayer(std::move(transformed), 1);
				}
				else if(operation.type == "trim")
				{
					if(!trimTransparent(
						requireLayer(images, inputRole),
						operation.threshold,
						transformed,
						error
					))
						return false;
					writeOutputLayer(std::move(transformed), layerScales[inputRole]);
				}
				else if(operation.type == "flip")
				{
					if(!flipImage(
						requireLayer(images, inputRole),
						operation.horizontal,
						operation.vertical,
						transformed,
						error
					))
						return false;
					writeOutputLayer(std::move(transformed), layerScales[inputRole]);
				}
				else if(operation.type == "rotate")
				{
					if(!rotateImage(
						requireLayer(images, inputRole),
						operation.angle,
						transformed,
						error
					))
						return false;
					writeOutputLayer(std::move(transformed), layerScales[inputRole]);
				}
				else if(operation.type == "key" || operation.type == "cutout")
				{
					if(!keyBackground(
						requireLayer(images, inputRole),
						operation.threshold,
						operation.tolerance,
						transformed,
						error
					))
						return false;
					writeOutputLayer(std::move(transformed), layerScales[inputRole]);
				}
				else if(operation.type == "contour")
				{
					if(!applyContourMask(
						requireLayer(images, inputRole),
						operation,
						transformed,
						error
					))
						return false;
					writeOutputLayer(std::move(transformed), layerScales[inputRole]);
				}
				else if(operation.type == "mask")
				{
					if(operation.guide.empty())
					{
						error = "Mask operation requires a guide layer.";
						return false;
					}
					const DecodedImage & inputLayer =
						requireLayer(images, inputRole);
					DecodedImage guideMask =
						requireLayer(images, operation.guide);
					if(!normalizeMask(guideMask, error))
						return false;
					if(guideMask.width != inputLayer.width
						|| guideMask.height != inputLayer.height)
					{
						DecodedImage resizedMask;
						if(!resizeArea(
							guideMask,
							inputLayer.width,
							inputLayer.height,
							resizedMask,
							error
						))
							return false;
						guideMask = std::move(resizedMask);
					}
					if(!applyAlphaMask(
						inputLayer,
						guideMask,
						transformed,
						error
					))
						return false;
					writeOutputLayer(std::move(transformed), layerScales[inputRole]);
				}
				else if(operation.type == "keep-black-border")
				{
					if(operation.guide.empty())
					{
						error = "Keep-black-border operation requires a guide layer.";
						return false;
					}
					if(!applyDetectedBlackBorder(
						requireLayer(images, inputRole),
						requireLayer(images, operation.guide),
						transformed,
						error,
						parseBlackBorderOptions(operation.mode, operation.color)
					))
						return false;
					writeOutputLayer(std::move(transformed), layerScales[inputRole]);
				}
				else if(operation.type == "strip-h3-shadow")
				{
					transformed = requireLayer(images, inputRole);
					if(transformed.width == 0 || transformed.height == 0
						|| transformed.pixels.size()
							!= static_cast<size_t>(transformed.width)
								* transformed.height * 4)
					{
						error = "Cannot strip H3 shadow from an invalid image.";
						return false;
					}
					HighResH3Shadow::stripShadowRgba(
						transformed.pixels.data(),
						transformed.width,
						transformed.height
					);
					writeOutputLayer(std::move(transformed), layerScales[inputRole]);
				}
				else if(operation.type == "composite-h3-shadow")
				{
					if(operation.guide.empty())
					{
						error = "Composite-h3-shadow operation requires a guide layer.";
						return false;
					}
					transformed = requireLayer(images, inputRole);
					const DecodedImage & guide = requireLayer(images, operation.guide);
					if(guide.width == 0 || guide.height == 0
						|| guide.pixels.size()
							!= static_cast<size_t>(guide.width) * guide.height * 4
						|| transformed.width == 0 || transformed.height == 0
						|| transformed.pixels.size()
							!= static_cast<size_t>(transformed.width)
								* transformed.height * 4)
					{
						error = "Cannot composite H3 shadow with an invalid image.";
						return false;
					}
					const HighResH3Shadow::Mode shadowMode =
						HighResH3Shadow::parseMode(
							operation.mode,
							HighResH3Shadow::Mode::Auto
						);
					if((shadowMode == HighResH3Shadow::Mode::Auto
							|| shadowMode == HighResH3Shadow::Mode::Guide)
						&& HighResH3Shadow::countShadowPixelsRgba(
							guide.pixels.data(),
							guide.width,
							guide.height
						) > 0)
					{
						std::vector<unsigned char> scaledShadowAlpha;
						const double scaleX =
							static_cast<double>(transformed.width)
							/ static_cast<double>(guide.width);
						const double scaleY =
							static_cast<double>(transformed.height)
							/ static_cast<double>(guide.height);
						bool usedProjected = false;
						if(shadowMode == HighResH3Shadow::Mode::Auto)
						{
							const HighResH3Shadow::ProjectionFit fit =
								HighResH3Shadow::fitProjectionRgba(
									guide.pixels.data(),
									guide.width,
									guide.height
								);
							if(fit.valid)
							{
								const HighResH3Shadow::BodyRect outputBody =
									HighResH3Shadow::findCreatureBodyBoundsRgba(
										transformed.pixels.data(),
										transformed.width,
										transformed.height
									);
								const double outputGroundY = !outputBody.empty()
									? static_cast<double>(
										outputBody.y + outputBody.height
									)
									: static_cast<double>(transformed.height);
								usedProjected =
									HighResH3Shadow::renderProjectedShadowRgba(
										transformed.pixels.data(),
										transformed.width,
										transformed.height,
										fit,
										outputGroundY,
										scaleX,
										scaleY,
										scaledShadowAlpha
									);
							}
						}
						if(!usedProjected)
						{
							std::vector<unsigned char> guideShadowAlpha;
							if(HighResH3Shadow::extractSeamDilatedGuideShadowRgba(
								guide.pixels.data(),
								guide.width,
								guide.height,
								guideShadowAlpha
							))
							{
								DecodedImage guideShadow;
								guideShadow.width = guide.width;
								guideShadow.height = guide.height;
								guideShadow.quantizationBits = 8;
								guideShadow.pixels.assign(
									guideShadowAlpha.size() * 4,
									0
								);
								for(size_t i = 0; i < guideShadowAlpha.size(); ++i)
									guideShadow.pixels[i * 4 + 3] = guideShadowAlpha[i];
								if(!resizeAlphaXbrz(
									guideShadow,
									transformed.width,
									transformed.height,
									scaledShadowAlpha,
									error
								))
									return false;
							}
						}
						if(!scaledShadowAlpha.empty())
						{
							HighResH3Shadow::blendShadowUnderRgba(
								transformed.pixels.data(),
								transformed.width,
								transformed.height,
								scaledShadowAlpha
							);
						}
					}
					writeOutputLayer(std::move(transformed), layerScales[inputRole]);
				}
				else if(operation.type == "fill-color")
				{
					const DecodedImage & sourceLayer =
						requireLayer(images, inputRole);
					const BlackBorderOptions colorOpt =
						parseBlackBorderOptions("color", operation.color);
					const double opacity = std::clamp(operation.opacity, 0.0, 1.0);
					std::string mode = operation.mode;
					std::transform(
						mode.begin(),
						mode.end(),
						mode.begin(),
						[](unsigned char ch)
						{
							return static_cast<char>(std::tolower(ch));
						}
					);
					if(mode.empty())
						mode = "background";
					transformed = sourceLayer;
					if(mode == "border")
					{
						const int borderScale = operation.scaleWithOutput
							? std::max(1, outputScale)
							: std::max(1, layerScales[inputRole]);
						const uint32_t thickness = static_cast<uint32_t>(
							std::max(1, scaledGeometry(operation.width, borderScale))
						);
						const uint32_t w = transformed.width;
						const uint32_t h = transformed.height;
						for(uint32_t y = 0; y < h; ++y)
						{
							for(uint32_t x = 0; x < w; ++x)
							{
								if(x >= thickness
									&& x + thickness < w
									&& y >= thickness
									&& y + thickness < h)
								{
									continue;
								}
								const size_t offset =
									(static_cast<size_t>(y) * w + x) * 4;
								transformed.pixels[offset + 0] = static_cast<unsigned char>(
									std::lround(
										transformed.pixels[offset + 0] * (1.0 - opacity)
										+ colorOpt.red * opacity
									)
								);
								transformed.pixels[offset + 1] = static_cast<unsigned char>(
									std::lround(
										transformed.pixels[offset + 1] * (1.0 - opacity)
										+ colorOpt.green * opacity
									)
								);
								transformed.pixels[offset + 2] = static_cast<unsigned char>(
									std::lround(
										transformed.pixels[offset + 2] * (1.0 - opacity)
										+ colorOpt.blue * opacity
									)
								);
								transformed.pixels[offset + 3] = static_cast<unsigned char>(
									std::max<int>(
										transformed.pixels[offset + 3],
										static_cast<int>(std::lround(255.0 * opacity))
									)
								);
							}
						}
					}
					else if(mode == "tint")
					{
						for(size_t offset = 0; offset + 3 < transformed.pixels.size(); offset += 4)
						{
							if(transformed.pixels[offset + 3] == 0)
								continue;
							transformed.pixels[offset + 0] = static_cast<unsigned char>(
								std::lround(
									transformed.pixels[offset + 0] * (1.0 - opacity)
									+ colorOpt.red * opacity
								)
							);
							transformed.pixels[offset + 1] = static_cast<unsigned char>(
								std::lround(
									transformed.pixels[offset + 1] * (1.0 - opacity)
									+ colorOpt.green * opacity
								)
							);
							transformed.pixels[offset + 2] = static_cast<unsigned char>(
								std::lround(
									transformed.pixels[offset + 2] * (1.0 - opacity)
									+ colorOpt.blue * opacity
								)
							);
						}
					}
					else
					{
						for(size_t offset = 0; offset + 3 < transformed.pixels.size(); offset += 4)
						{
							const double fgAlpha =
								static_cast<double>(transformed.pixels[offset + 3]) / 255.0;
							const double bgAlpha = opacity * (1.0 - fgAlpha);
							const double outAlpha = fgAlpha + bgAlpha;
							if(outAlpha <= 1e-6)
								continue;
							transformed.pixels[offset + 0] = static_cast<unsigned char>(
								std::lround(
									(transformed.pixels[offset + 0] * fgAlpha
										+ colorOpt.red * bgAlpha) / outAlpha
								)
							);
							transformed.pixels[offset + 1] = static_cast<unsigned char>(
								std::lround(
									(transformed.pixels[offset + 1] * fgAlpha
										+ colorOpt.green * bgAlpha) / outAlpha
								)
							);
							transformed.pixels[offset + 2] = static_cast<unsigned char>(
								std::lround(
									(transformed.pixels[offset + 2] * fgAlpha
										+ colorOpt.blue * bgAlpha) / outAlpha
								)
							);
							transformed.pixels[offset + 3] = static_cast<unsigned char>(
								std::lround(std::clamp(outAlpha, 0.0, 1.0) * 255.0)
							);
						}
					}
					writeOutputLayer(std::move(transformed), layerScales[inputRole]);
				}
				else if(operation.type == "composite")
				{
					const std::string foregroundRole =
						operation.input.empty() ? "foreground" : operation.input;
					const std::string backgroundRole =
						operation.guide.empty() ? currentRole : operation.guide;
					const std::string compositeOutput =
						operation.output.empty() ? backgroundRole : operation.output;
					const DecodedImage & background =
						requireLayer(images, backgroundRole);
					const DecodedImage & foreground =
						requireLayer(images, foregroundRole);
					int left = scaledGeometry(operation.left, geometryScale);
					int top = scaledGeometry(operation.top, geometryScale);
					if(operation.anchor == "box-center"
						&& operation.width > 0.0
						&& operation.height > 0.0)
					{
						left = scaledGeometry(
							operation.left + operation.width * 0.5,
							geometryScale
						) - static_cast<int>(foreground.width) / 2;
						top = scaledGeometry(
							operation.top + operation.height * 0.5,
							geometryScale
						) - static_cast<int>(foreground.height) / 2;
					}
					else
					{
						if(operation.anchor == "center"
							|| operation.anchor == "bottom-center"
							|| operation.anchor == "top-center")
						{
							left = (
								static_cast<int>(background.width)
								- static_cast<int>(foreground.width)
							) / 2;
						}
						else if(operation.anchor == "center-right")
						{
							left = static_cast<int>(background.width)
								- static_cast<int>(foreground.width);
						}
						if(operation.anchor == "center"
							|| operation.anchor == "center-left"
							|| operation.anchor == "center-right")
						{
							top = (
								static_cast<int>(background.height)
								- static_cast<int>(foreground.height)
							) / 2;
						}
						else if(operation.anchor == "bottom-center")
						{
							top = static_cast<int>(background.height)
								- static_cast<int>(foreground.height);
						}
					}
					if(!compositeImage(
						background,
						foreground,
						left,
						top,
						transformed,
						error,
						operation.opacity
					))
						return false;
					images[compositeOutput] = std::move(transformed);
					layerScales[compositeOutput] =
						std::max(1, layerScales[backgroundRole]);
					rawSourceLayers[compositeOutput] = false;
					currentRole = compositeOutput;
				}
				else if(operation.type == "canvas")
				{
					if(!placeOnCanvas(
						requireLayer(images, inputRole),
						static_cast<uint32_t>(
							std::max(1, scaledGeometry(operation.width, geometryScale))
						),
						static_cast<uint32_t>(
							std::max(1, scaledGeometry(operation.height, geometryScale))
						),
						scaledGeometry(operation.left, geometryScale),
						scaledGeometry(operation.top, geometryScale),
						transformed,
						error
					))
						return false;
					writeOutputLayer(std::move(transformed), 1);
				}
				else
				{
					error = "Unknown mapping operation '" + operation.type + "'.";
					return false;
				}
			}
		}
		else if(mapping.mode == "compose" && order.size() > 1)
		{
			for(size_t index = 1; index < order.size(); ++index)
			{
				DecodedImage transformed;
				if(!compositeImage(
					requireLayer(images, currentRole),
					requireLayer(images, order[index]),
					0,
					0,
					transformed,
					error
				))
					return false;
				requireLayer(images, currentRole) = std::move(transformed);
			}
		}

		output = requireLayer(images, currentRole);
		if(output.quantizationBits == 0)
			output.quantizationBits = 8;
		if(mapping.target.canvas)
		{
			DecodedImage canvas;
			if(!placeOnCanvas(
				output,
				mapping.target.canvas->width,
				mapping.target.canvas->height,
				mapping.target.canvas->left,
				mapping.target.canvas->top,
				canvas,
				error
			))
				return false;
			output = std::move(canvas);
		}
		return true;
	}
	catch(const std::exception & exception)
	{
		error = exception.what();
		return false;
	}
}
}
