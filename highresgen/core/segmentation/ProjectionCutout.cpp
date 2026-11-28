/*
 * ProjectionCutout.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "ProjectionCutout.h"
#include "OpenCVGrabCut.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <utility>
#include <vector>

namespace
{
struct BinaryMask
{
	int width = 0;
	int height = 0;
	std::vector<uchar> pixels;

	bool empty() const
	{
		return width <= 0 || height <= 0 || pixels.empty();
	}
};

BinaryMask imageToMask(const QImage & image)
{
	if(image.isNull())
		return {};
	const QImage grayscale = image.convertToFormat(QImage::Format_Grayscale8);
	BinaryMask result;
	result.width = grayscale.width();
	result.height = grayscale.height();
	result.pixels.resize(static_cast<size_t>(result.width) * result.height);
	for(int y = 0; y < result.height; ++y)
	{
		const uchar * row = grayscale.constScanLine(y);
		std::transform(
			row,
			row + result.width,
			result.pixels.begin() + static_cast<ptrdiff_t>(y) * result.width,
			[](uchar value)
			{
				return value >= 128 ? 255 : 0;
			}
		);
	}
	return result;
}

std::vector<QPoint> ellipseOffsets(int radius)
{
	std::vector<QPoint> result;
	for(int y = -radius; y <= radius; ++y)
	{
		for(int x = -radius; x <= radius; ++x)
		{
			if(x * x + y * y <= radius * radius)
				result.emplace_back(x, y);
		}
	}
	return result;
}

BinaryMask morphology(const BinaryMask & mask, int radius, bool dilate)
{
	if(mask.empty() || radius <= 0)
		return mask;
	const auto offsets = ellipseOffsets(radius);
	BinaryMask result = mask;
	for(int y = 0; y < mask.height; ++y)
	{
		for(int x = 0; x < mask.width; ++x)
		{
			bool selected = !dilate;
			for(const QPoint & offset : offsets)
			{
				const int sampleX = std::clamp(x + offset.x(), 0, mask.width - 1);
				const int sampleY = std::clamp(y + offset.y(), 0, mask.height - 1);
				const bool value = mask.pixels[static_cast<size_t>(sampleY) * mask.width + sampleX] != 0;
				selected = dilate ? selected || value : selected && value;
				if(selected == dilate)
					break;
			}
			result.pixels[static_cast<size_t>(y) * mask.width + x] = selected ? 255 : 0;
		}
	}
	return result;
}

BinaryMask openMask(const BinaryMask & mask, int radius)
{
	return morphology(morphology(mask, radius, false), radius, true);
}

BinaryMask closeMask(const BinaryMask & mask, int radius)
{
	return morphology(morphology(mask, radius, true), radius, false);
}

std::vector<std::vector<int>> connectedComponents(const std::vector<uchar> & mask, int width, int height)
{
	constexpr std::array<QPoint, 8> neighbors{{
		{-1, -1}, {0, -1}, {1, -1},
		{-1, 0}, {1, 0},
		{-1, 1}, {0, 1}, {1, 1},
	}};

	std::vector<uchar> visited(mask.size());
	std::vector<std::vector<int>> components;
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			const int start = y * width + x;
			if(visited[start] || !mask[start])
				continue;
			components.emplace_back();
			std::vector<int> & component = components.back();
			component.push_back(start);
			visited[start] = 1;
			for(size_t index = 0; index < component.size(); ++index)
			{
				const int current = component[index];
				const int currentX = current % width;
				const int currentY = current / width;
				for(const QPoint & offset : neighbors)
				{
					const int neighborX = currentX + offset.x();
					const int neighborY = currentY + offset.y();
					if(neighborX < 0 || neighborX >= width || neighborY < 0 || neighborY >= height)
						continue;
					const int neighbor = neighborY * width + neighborX;
					if(visited[neighbor] || !mask[neighbor])
						continue;
					visited[neighbor] = 1;
					component.push_back(neighbor);
				}
			}
		}
	}
	return components;
}

std::vector<std::vector<int>> connectedComponents4(
	const std::vector<uchar> & mask,
	int width,
	int height
)
{
	std::vector<uchar> visited(mask.size());
	std::vector<std::vector<int>> components;
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			const int start = y * width + x;
			if(visited[start] || !mask[start])
				continue;
			components.emplace_back();
			std::vector<int> & component = components.back();
			component.push_back(start);
			visited[start] = 1;
			for(size_t index = 0; index < component.size(); ++index)
			{
				const int current = component[index];
				const int currentX = current % width;
				const int currentY = current / width;
				const auto add = [&](int neighbor)
				{
					if(visited[neighbor] || !mask[neighbor])
						return;
					visited[neighbor] = 1;
					component.push_back(neighbor);
				};
				if(currentX > 0)
					add(current - 1);
				if(currentX + 1 < width)
					add(current + 1);
				if(currentY > 0)
					add(current - width);
				if(currentY + 1 < height)
					add(current + width);
			}
		}
	}
	return components;
}

BinaryMask removeSmallComponents(const BinaryMask & mask, int minimumPixels)
{
	BinaryMask result = mask;
	std::fill(result.pixels.begin(), result.pixels.end(), 0);
	for(const std::vector<int> & component : connectedComponents(mask.pixels, mask.width, mask.height))
	{
		if(static_cast<int>(component.size()) < minimumPixels)
			continue;
		for(int index : component)
			result.pixels[index] = 255;
	}
	return result;
}

void fillSmallHoles(BinaryMask & mask, int maximumPixels)
{
	std::vector<uchar> background(mask.pixels.size());
	for(size_t index = 0; index < mask.pixels.size(); ++index)
		background[index] = mask.pixels[index] ? 0 : 255;

	for(const std::vector<int> & component : connectedComponents4(background, mask.width, mask.height))
	{
		if(static_cast<int>(component.size()) > maximumPixels)
			continue;
		const bool touchesBorder = std::any_of(
			component.begin(),
			component.end(),
			[&mask](int index)
			{
				const int x = index % mask.width;
				const int y = index / mask.width;
				return x == 0 || x + 1 == mask.width || y == 0 || y + 1 == mask.height;
			}
		);
		if(touchesBorder)
			continue;
		for(int index : component)
			mask.pixels[index] = 255;
	}
}

std::vector<float> gaussianKernel(double sigma, int requestedRadius = 0)
{
	const int radius = requestedRadius > 0
		? requestedRadius
		: std::max(1, static_cast<int>(std::ceil(sigma * 3.0)));
	std::vector<float> kernel(radius * 2 + 1);
	double sum = 0.0;
	for(int offset = -radius; offset <= radius; ++offset)
	{
		const double value = std::exp(-offset * offset / (2.0 * sigma * sigma));
		kernel[offset + radius] = static_cast<float>(value);
		sum += value;
	}
	for(float & value : kernel)
		value /= static_cast<float>(sum);
	return kernel;
}

int reflect101(int coordinate, int size)
{
	if(size <= 1)
		return 0;
	while(coordinate < 0 || coordinate >= size)
	{
		if(coordinate < 0)
			coordinate = -coordinate;
		else
			coordinate = 2 * size - coordinate - 2;
	}
	return coordinate;
}

std::vector<float> gaussianBlur(
	const std::vector<float> & input,
	int width,
	int height,
	double sigma,
	int requestedRadius = 0
)
{
	const std::vector<float> kernel = gaussianKernel(sigma, requestedRadius);
	const int radius = static_cast<int>(kernel.size()) / 2;
	std::vector<float> horizontal(input.size());
	std::vector<float> result(input.size());
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			float value = 0.0f;
			for(int offset = -radius; offset <= radius; ++offset)
			{
				const int sampleX = reflect101(x + offset, width);
				value += input[static_cast<size_t>(y) * width + sampleX]
					* kernel[offset + radius];
			}
			horizontal[static_cast<size_t>(y) * width + x] = value;
		}
	}
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			float value = 0.0f;
			for(int offset = -radius; offset <= radius; ++offset)
			{
				const int sampleY = reflect101(y + offset, height);
				value += horizontal[static_cast<size_t>(sampleY) * width + x]
					* kernel[offset + radius];
			}
			result[static_cast<size_t>(y) * width + x] = value;
		}
	}
	return result;
}

std::vector<float> grayscale(const QImage & source)
{
	const QImage rgba = source.convertToFormat(QImage::Format_RGBA8888);
	std::vector<float> result(static_cast<size_t>(rgba.width()) * rgba.height());
	for(int y = 0; y < rgba.height(); ++y)
	{
		const uchar * row = rgba.constScanLine(y);
		for(int x = 0; x < rgba.width(); ++x)
		{
			const double value =
				0.299 * row[x * 4]
				+ 0.587 * row[x * 4 + 1]
				+ 0.114 * row[x * 4 + 2];
			result[static_cast<size_t>(y) * rgba.width() + x] =
				static_cast<float>(std::lround(value));
		}
	}
	return result;
}

bool insideEllipse(
	double x,
	double y,
	const HighResProjectionCutout::Ellipse & region,
	int width,
	int height
)
{
	const double centerX = region.center.x() * width;
	const double centerY = region.center.y() * height;
	const double radiusX = std::max(1.0, region.radii.width() * width);
	const double radiusY = std::max(1.0, region.radii.height() * height);
	const double radians = region.angle * std::numbers::pi / 180.0;
	const double cosine = std::cos(radians);
	const double sine = std::sin(radians);
	const double deltaX = x - centerX;
	const double deltaY = y - centerY;
	const double localX = cosine * deltaX + sine * deltaY;
	const double localY = -sine * deltaX + cosine * deltaY;
	return localX * localX / (radiusX * radiusX) + localY * localY / (radiusY * radiusY) <= 1.0;
}

std::vector<float> closeProjection(std::vector<float> values, int width, int height, int radius)
{
	const auto offsets = ellipseOffsets(radius);
	std::vector<float> dilated(values.size());
	std::vector<float> result(values.size());
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			float value = 0.0f;
			for(const QPoint & offset : offsets)
			{
				const int sampleX = std::clamp(x + offset.x(), 0, width - 1);
				const int sampleY = std::clamp(y + offset.y(), 0, height - 1);
				value = std::max(
					value,
					values[static_cast<size_t>(sampleY) * width + sampleX]
				);
			}
			dilated[static_cast<size_t>(y) * width + x] = value;
		}
	}
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			float value = std::numeric_limits<float>::max();
			for(const QPoint & offset : offsets)
			{
				const int sampleX = std::clamp(x + offset.x(), 0, width - 1);
				const int sampleY = std::clamp(y + offset.y(), 0, height - 1);
				value = std::min(
					value,
					dilated[static_cast<size_t>(sampleY) * width + sampleX]
				);
			}
			result[static_cast<size_t>(y) * width + x] = value;
		}
	}
	return result;
}
}

QImage HighResProjectionCutout::createAlpha(
	const QImage & source,
	const QImage & roughMask,
	const Options & options
)
{
	if(source.isNull())
		return {};
	const QImage rgba = source.convertToFormat(QImage::Format_RGBA8888);
	BinaryMask rough = roughMask.isNull() ? BinaryMask{rgba.width(), rgba.height(), {} } : imageToMask(roughMask);
	if(rough.empty())
	{
		rough.width = rgba.width();
		rough.height = rgba.height();
		rough.pixels.assign(static_cast<size_t>(rough.width) * rough.height, 255);
	}
	if(rough.width != rgba.width() || rough.height != rgba.height())
		return {};

	BinaryMask base = rough;
	for(int y = 0; y < rgba.height(); ++y)
	{
		const uchar * row = rgba.constScanLine(y);
		for(int x = 0; x < rgba.width(); ++x)
		{
			const int value = std::max({row[x * 4], row[x * 4 + 1], row[x * 4 + 2]});
			const size_t index = static_cast<size_t>(y) * rgba.width() + x;
			base.pixels[index] = base.pixels[index] && value > options.valueThreshold ? 255 : 0;
		}
	}

	BinaryMask core = openMask(base, options.coreOpenRadius);
	core = removeSmallComponents(core, options.minimumComponentPixels);
	const BinaryMask supported = morphology(core, options.coreSupportRadius, true);
	BinaryMask initial = base;
	for(size_t index = 0; index < initial.pixels.size(); ++index)
		initial.pixels[index] = base.pixels[index] && supported.pixels[index] ? 255 : 0;
	initial = closeMask(initial, options.closeRadius);
	fillSmallHoles(initial, options.maximumFilledHolePixels);

	const BinaryMask probableBackground = morphology(
		initial,
		options.grabCutBackgroundBandRadius,
		true
	);
	const BinaryMask definiteForeground = morphology(
		initial,
		options.grabCutForegroundErodeRadius,
		false
	);
	QImage grabCutLabels(rgba.size(), QImage::Format_Grayscale8);
	for(int y = 0; y < grabCutLabels.height(); ++y)
	{
		uchar * row = grabCutLabels.scanLine(y);
		for(int x = 0; x < grabCutLabels.width(); ++x)
		{
			const size_t index = static_cast<size_t>(y) * grabCutLabels.width() + x;
			row[x] = probableBackground.pixels[index]
				? HighResOpenCVGrabCut::ProbableBackground
				: HighResOpenCVGrabCut::Background;
			if(initial.pixels[index])
				row[x] = HighResOpenCVGrabCut::ProbableForeground;
			if(definiteForeground.pixels[index])
				row[x] = HighResOpenCVGrabCut::Foreground;
		}
	}
	const QImage refined = HighResOpenCVGrabCut::refine(
		rgba,
		grabCutLabels,
		options.grabCutIterations
	);
	BinaryMask body = imageToMask(refined);
	body = openMask(body, options.outlineOpenRadius);

	std::vector<float> bodyValues(body.pixels.size());
	std::transform(
		body.pixels.begin(),
		body.pixels.end(),
		bodyValues.begin(),
		[](uchar value)
		{
			return static_cast<float>(value);
		}
	);
	bodyValues = gaussianBlur(bodyValues, body.width, body.height, options.outlineBlurSigma);
	for(size_t index = 0; index < bodyValues.size(); ++index)
		body.pixels[index] = bodyValues[index] >= 127.5f ? 255 : 0;
	std::transform(
		body.pixels.begin(),
		body.pixels.end(),
		bodyValues.begin(),
		[](uchar value)
		{
			return static_cast<float>(value);
		}
	);

	const std::vector<float> luminance = grayscale(rgba);
	const std::vector<float> background = gaussianBlur(
		luminance,
		rgba.width(),
		rgba.height(),
		options.projectionBackgroundSigma
	);
	std::vector<float> projected(luminance.size());
	for(int y = 0; y < rgba.height(); ++y)
	{
		for(int x = 0; x < rgba.width(); ++x)
		{
			const size_t index = static_cast<size_t>(y) * rgba.width() + x;
			const double ratio = std::clamp(
				(
					1.0
					- luminance[index] / std::max(1.0f, background[index])
					- options.projectionOffset
				)
					* options.projectionGain,
				0.0,
				options.projectionMaximum
			);
			bool inRegion = false;
			for(const Ellipse & region : options.projectionRegions)
			{
				if(insideEllipse(x, y, region, rgba.width(), rgba.height()))
				{
					inRegion = true;
					break;
				}
			}
			projected[index] = inRegion && !body.pixels[index]
				? static_cast<float>(ratio * 255.0)
				: 0.0f;
		}
	}
	projected = closeProjection(
		std::move(projected),
		rgba.width(),
		rgba.height(),
		options.projectionCloseRadius
	);
	projected = gaussianBlur(
		projected,
		rgba.width(),
		rgba.height(),
		options.projectionBlurSigma
	);

	std::vector<float> bodyAlpha = bodyValues;
	bodyAlpha = gaussianBlur(
		bodyAlpha,
		rgba.width(),
		rgba.height(),
		options.alphaBlurSigma,
		options.alphaBlurRadius
	);
	QImage result(rgba.size(), QImage::Format_Grayscale8);
	for(int y = 0; y < result.height(); ++y)
	{
		uchar * row = result.scanLine(y);
		for(int x = 0; x < result.width(); ++x)
		{
			const size_t index = static_cast<size_t>(y) * result.width() + x;
			const float shadow = projected[index] * static_cast<float>(options.projectionOpacity);
			row[x] = static_cast<uchar>(std::clamp(
				std::lround(std::max(bodyAlpha[index], shadow)),
				0L,
				255L
			));
		}
	}
	return result;
}
