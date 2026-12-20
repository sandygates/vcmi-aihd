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

#include <algorithm>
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

int scaledGeometry(int value, int scale)
{
	if(value == 0 || scale == 1)
		return value;
	const int64_t result =
		static_cast<int64_t>(value) * std::max(1, scale);
	if(result > std::numeric_limits<int>::max()
		|| result < std::numeric_limits<int>::min())
		throw std::invalid_argument("Scaled mapping geometry is out of range.");
	return static_cast<int>(result);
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
}

bool processMappingLayers(
	const ManifestMapping & mapping,
	std::vector<MappingLayer> layers,
	DecodedImage & output,
	std::string & error,
	int outputScale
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
		std::vector<std::string> order;
		for(MappingLayer & layer : layers)
		{
			if(!images.emplace(layer.role, std::move(layer.image)).second)
			{
				error = "Mapping source role '" + layer.role + "' is duplicated.";
				return false;
			}
			order.push_back(layer.role);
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
				const int geometryScale = operation.scaleWithOutput
					? std::max(1, outputScale)
					: 1;
				if(inputRole == "mask"
					&& !normalizeMask(
						requireLayer(images, inputRole),
						error
					))
					return false;
				DecodedImage transformed;
				if(operation.type == "crop" || operation.type == "crop-upscaled")
				{
					if(!cropImage(
						requireLayer(images, inputRole),
						scaledGeometry(operation.x, geometryScale),
						scaledGeometry(operation.y, geometryScale),
						static_cast<uint32_t>(
							scaledGeometry(operation.width, geometryScale)
						),
						static_cast<uint32_t>(
							scaledGeometry(operation.height, geometryScale)
						),
						transformed,
						error
					))
						return false;
					requireLayer(images, inputRole) = std::move(transformed);
				}
				else if(operation.type == "resize")
				{
					if(!resizeArea(
						requireLayer(images, inputRole),
						static_cast<uint32_t>(
							scaledGeometry(operation.width, geometryScale)
						),
						static_cast<uint32_t>(
							scaledGeometry(operation.height, geometryScale)
						),
						transformed,
						error
					))
						return false;
					requireLayer(images, inputRole) = std::move(transformed);
				}
				else if(operation.type == "fit")
				{
					if(!fitImage(
						requireLayer(images, inputRole),
						static_cast<uint32_t>(
							scaledGeometry(operation.width, geometryScale)
						),
						static_cast<uint32_t>(
							scaledGeometry(operation.height, geometryScale)
						),
						operation.fit,
						transformed,
						error
					))
						return false;
					requireLayer(images, inputRole) = std::move(transformed);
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
					requireLayer(images, inputRole) = std::move(transformed);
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
					requireLayer(images, inputRole) = std::move(transformed);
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
					requireLayer(images, inputRole) = std::move(transformed);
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
					requireLayer(images, inputRole) = std::move(transformed);
				}
				else if(operation.type == "mask")
				{
					if(operation.guide.empty())
					{
						error = "Mask operation requires a guide layer.";
						return false;
					}
					if(!applyAlphaMask(
						requireLayer(images, inputRole),
						requireLayer(images, operation.guide),
						transformed,
						error
					))
						return false;
					requireLayer(images, inputRole) = std::move(transformed);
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
						error
					))
						return false;
					requireLayer(images, inputRole) = std::move(transformed);
				}
				else if(operation.type == "composite")
				{
					const std::string foregroundRole =
						operation.input.empty() ? "foreground" : operation.input;
					const std::string backgroundRole =
						operation.guide.empty() ? currentRole : operation.guide;
					const DecodedImage & background =
						requireLayer(images, backgroundRole);
					const DecodedImage & foreground =
						requireLayer(images, foregroundRole);
					int left = operation.left;
					int top = operation.top;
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
					if(!compositeImage(
						background,
						foreground,
						left,
						top,
						transformed,
						error
					))
						return false;
					requireLayer(images, backgroundRole) = std::move(transformed);
					currentRole = backgroundRole;
				}
				else if(operation.type == "canvas")
				{
					if(!placeOnCanvas(
						requireLayer(images, inputRole),
						static_cast<uint32_t>(
							scaledGeometry(operation.width, geometryScale)
						),
						static_cast<uint32_t>(
							scaledGeometry(operation.height, geometryScale)
						),
						scaledGeometry(operation.left, geometryScale),
						scaledGeometry(operation.top, geometryScale),
						transformed,
						error
					))
						return false;
					requireLayer(images, inputRole) = std::move(transformed);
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
