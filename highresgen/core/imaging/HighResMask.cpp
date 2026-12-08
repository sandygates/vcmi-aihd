/*
 * HighResMask.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "HighResMask.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace
{
int rounded(double value)
{
	return static_cast<int>(std::nearbyint(value));
}
}

std::vector<uchar> HighResMask::morphology(
	const std::vector<uchar> & mask,
	int width,
	int height,
	int radius,
	bool dilate
)
{
	radius = std::max(0, radius);
	std::vector<uchar> result(mask.size());
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			bool selected = !dilate;
			for(int offsetY = -radius; offsetY <= radius; ++offsetY)
			{
				const int sampleY = std::clamp(y + offsetY, 0, height - 1);
				for(int offsetX = -radius; offsetX <= radius; ++offsetX)
				{
					const int sampleX = std::clamp(x + offsetX, 0, width - 1);
					const bool value = mask[static_cast<size_t>(sampleY) * width + sampleX] != 0;
					selected = dilate ? selected || value : selected && value;
				}
			}
			result[static_cast<size_t>(y) * width + x] = selected ? 255 : 0;
		}
	}
	return result;
}

std::vector<std::vector<int>> HighResMask::connectedComponents(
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

std::vector<uchar> HighResMask::fillHoles(
	const std::vector<uchar> & mask,
	int width,
	int height
)
{
	std::vector<uchar> outside(mask.size());
	std::vector<int> queue;
	queue.reserve(mask.size());
	const auto addOutside = [&](int index)
	{
		if(outside[index] || mask[index])
			return;
		outside[index] = 1;
		queue.push_back(index);
	};

	for(int x = 0; x < width; ++x)
	{
		addOutside(x);
		addOutside((height - 1) * width + x);
	}
	for(int y = 1; y + 1 < height; ++y)
	{
		addOutside(y * width);
		addOutside(y * width + width - 1);
	}

	for(size_t queueIndex = 0; queueIndex < queue.size(); ++queueIndex)
	{
		const int current = queue[queueIndex];
		const int currentX = current % width;
		const int currentY = current / width;
		if(currentX > 0)
			addOutside(current - 1);
		if(currentX + 1 < width)
			addOutside(current + 1);
		if(currentY > 0)
			addOutside(current - width);
		if(currentY + 1 < height)
			addOutside(current + width);
	}

	std::vector<uchar> result(mask.size());
	for(size_t index = 0; index < mask.size(); ++index)
		result[index] = mask[index] || !outside[index] ? 255 : 0;
	return result;
}

QRect HighResMask::alphaBounds(const QImage & image, int minimumAlpha)
{
	if(image.isNull())
		return {};

	const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
	int minX = rgba.width();
	int minY = rgba.height();
	int maxX = -1;
	int maxY = -1;
	for(int y = 0; y < rgba.height(); ++y)
	{
		const uchar * row = rgba.constScanLine(y);
		for(int x = 0; x < rgba.width(); ++x)
		{
			if(row[x * 4 + 3] < minimumAlpha)
				continue;

			minX = std::min(minX, x);
			minY = std::min(minY, y);
			maxX = std::max(maxX, x);
			maxY = std::max(maxY, y);
		}
	}
	if(maxX < minX || maxY < minY)
		return {};
	return QRect(minX, minY, maxX - minX + 1, maxY - minY + 1);
}

void HighResMask::clearMaskedPixels(QImage & image, const QImage & mask)
{
	if(image.isNull() || mask.size() != image.size())
		return;

	image = image.convertToFormat(QImage::Format_RGBA8888);
	image.detach();
	for(int y = 0; y < image.height(); ++y)
	{
		uchar * row = image.scanLine(y);
		const QRgb * maskRow = reinterpret_cast<const QRgb *>(mask.constScanLine(y));
		for(int x = 0; x < image.width(); ++x)
		{
			if(qAlpha(maskRow[x]) != 0)
				row[x * 4 + 3] = 0;
		}
	}
}

QImage HighResMask::antialiasAlphaEdges(const QImage & image)
{
	if(image.isNull() || !image.hasAlphaChannel())
		return image;

	const QImage source = image.convertToFormat(QImage::Format_RGBA8888);
	if(source.isNull())
		return {};

	bool hasTransparency = false;
	for(int y = 0; y < source.height() && !hasTransparency; ++y)
	{
		const uchar * row = source.constScanLine(y);
		for(int x = 0; x < source.width(); ++x)
		{
			if(row[x * 4 + 3] != 255)
			{
				hasTransparency = true;
				break;
			}
		}
	}
	if(!hasTransparency)
		return image;

	static constexpr std::array<std::array<int, 3>, 3> weights{{
		{{1, 2, 1}},
		{{2, 4, 2}},
		{{1, 2, 1}},
	}};

	QImage result(source.size(), QImage::Format_RGBA8888);
	if(result.isNull())
		return {};
	for(int y = 0; y < source.height(); ++y)
	{
		uchar * outputRow = result.scanLine(y);
		for(int x = 0; x < source.width(); ++x)
		{
			uchar minimumAlpha = 255;
			uchar maximumAlpha = 0;
			for(int offsetY = -1; offsetY <= 1; ++offsetY)
			{
				const int sampleY = std::clamp(y + offsetY, 0, source.height() - 1);
				const uchar * sampleRow = source.constScanLine(sampleY);
				for(int offsetX = -1; offsetX <= 1; ++offsetX)
				{
					const int sampleX = std::clamp(x + offsetX, 0, source.width() - 1);
					const uchar alpha = sampleRow[sampleX * 4 + 3];
					minimumAlpha = std::min(minimumAlpha, alpha);
					maximumAlpha = std::max(maximumAlpha, alpha);
				}
			}

			uchar * output = outputRow + x * 4;
			if(minimumAlpha == maximumAlpha)
			{
				std::copy_n(source.constScanLine(y) + x * 4, 4, output);
				continue;
			}

			// Smooth in premultiplied space so transparent RGB cannot create dark fringes.
			int alphaSum = 0;
			std::array<int, 3> colorSum{};
			for(int offsetY = -1; offsetY <= 1; ++offsetY)
			{
				const int sampleY = std::clamp(y + offsetY, 0, source.height() - 1);
				const uchar * sampleRow = source.constScanLine(sampleY);
				for(int offsetX = -1; offsetX <= 1; ++offsetX)
				{
					const int sampleX = std::clamp(x + offsetX, 0, source.width() - 1);
					const uchar * sample = sampleRow + sampleX * 4;
					const int weight = weights[offsetY + 1][offsetX + 1];
					const int weightedAlpha = sample[3] * weight;
					alphaSum += weightedAlpha;
					for(int channel = 0; channel < 3; ++channel)
						colorSum[channel] += sample[channel] * weightedAlpha;
				}
			}

			const int alpha = std::clamp((alphaSum + 8) / 16, 0, 255);
			if(alpha == 0)
			{
				std::fill_n(output, 4, 0);
				continue;
			}
			for(int channel = 0; channel < 3; ++channel)
				output[channel] = static_cast<uchar>(std::clamp((colorSum[channel] + alphaSum / 2) / alphaSum, 0, 255));
			output[3] = static_cast<uchar>(alpha);
		}
	}
	return result;
}

QImage HighResMask::resizeNearest(const QImage & input, const QSize & size)
{
	const QImage source = input.convertToFormat(QImage::Format_RGBA8888);
	QImage result(size, QImage::Format_RGBA8888);
	if(source.isNull() || result.isNull())
		return {};
	for(int y = 0; y < size.height(); ++y)
	{
		const int sourceY = std::min(source.height() - 1, y * source.height() / size.height());
		const uchar * sourceRow = source.constScanLine(sourceY);
		uchar * resultRow = result.scanLine(y);
		for(int x = 0; x < size.width(); ++x)
		{
			const int sourceX = std::min(source.width() - 1, x * source.width() / size.width());
			std::copy_n(sourceRow + sourceX * 4, 4, resultRow + x * 4);
		}
	}
	return result;
}

QImage HighResMask::resizePremultiplied(const QImage & input, const QSize & size)
{
	const QImage source = input.convertToFormat(QImage::Format_RGBA8888);
	QImage result(size, QImage::Format_RGBA8888);
	if(source.isNull() || result.isNull())
		return {};

	const auto sample = [&source](int x, int y)
	{
		const uchar * pixel = source.constScanLine(y) + x * 4;
		const double alpha = pixel[3] / 255.0;
		return std::array<double, 4>{{
			pixel[0] * alpha,
			pixel[1] * alpha,
			pixel[2] * alpha,
			static_cast<double>(pixel[3]),
		}};
	};
	for(int y = 0; y < size.height(); ++y)
	{
		const double sourceY = (y + 0.5) * source.height() / size.height() - 0.5;
		int top = static_cast<int>(std::floor(sourceY));
		int bottom = top + 1;
		double vertical = sourceY - top;
		if(top < 0)
		{
			top = 0;
			bottom = 0;
			vertical = 0.0;
		}
		if(bottom >= source.height())
		{
			top = source.height() - 1;
			bottom = top;
			vertical = 0.0;
		}

		uchar * resultRow = result.scanLine(y);
		for(int x = 0; x < size.width(); ++x)
		{
			const double sourceX = (x + 0.5) * source.width() / size.width() - 0.5;
			int left = static_cast<int>(std::floor(sourceX));
			int right = left + 1;
			double horizontal = sourceX - left;
			if(left < 0)
			{
				left = 0;
				right = 0;
				horizontal = 0.0;
			}
			if(right >= source.width())
			{
				left = source.width() - 1;
				right = left;
				horizontal = 0.0;
			}

			const auto topLeft = sample(left, top);
			const auto topRight = sample(right, top);
			const auto bottomLeft = sample(left, bottom);
			const auto bottomRight = sample(right, bottom);
			std::array<double, 4> value;
			for(int channel = 0; channel < 4; ++channel)
			{
				const double upper = topLeft[channel] * (1.0 - horizontal) + topRight[channel] * horizontal;
				const double lower = bottomLeft[channel] * (1.0 - horizontal) + bottomRight[channel] * horizontal;
				value[channel] = upper * (1.0 - vertical) + lower * vertical;
			}

			const double alpha = std::clamp(value[3], 0.0, 255.0);
			uchar * output = resultRow + x * 4;
			if(alpha <= 0.0)
			{
				output[0] = 0;
				output[1] = 0;
				output[2] = 0;
				output[3] = 0;
				continue;
			}
			output[0] = static_cast<uchar>(std::clamp(value[0] * 255.0 / alpha + 0.5, 0.0, 255.0));
			output[1] = static_cast<uchar>(std::clamp(value[1] * 255.0 / alpha + 0.5, 0.0, 255.0));
			output[2] = static_cast<uchar>(std::clamp(value[2] * 255.0 / alpha + 0.5, 0.0, 255.0));
			output[3] = static_cast<uchar>(alpha + 0.5);
		}
	}
	return result;
}

void HighResMask::copyImage(
	QImage & destination,
	const QPoint & position,
	const QImage & sourceImage
)
{
	const QImage source = sourceImage.convertToFormat(QImage::Format_RGBA8888);
	destination = destination.convertToFormat(QImage::Format_RGBA8888);
	if(source.isNull() || destination.isNull())
		return;
	for(int y = 0; y < source.height(); ++y)
	{
		const int targetY = position.y() + y;
		if(targetY < 0 || targetY >= destination.height())
			continue;
		const int sourceX = std::max(0, -position.x());
		const int targetX = std::max(0, position.x());
		const int width = std::min(source.width() - sourceX, destination.width() - targetX);
		if(width <= 0)
			continue;
		std::copy_n(
			source.constScanLine(y) + sourceX * 4,
			width * 4,
			destination.scanLine(targetY) + targetX * 4
		);
	}
}

void HighResMask::compositeAtop(QImage & baseImage, const QImage & overlayImage)
{
	QImage base = baseImage.convertToFormat(QImage::Format_RGBA8888);
	const QImage overlay = overlayImage.convertToFormat(QImage::Format_RGBA8888);
	if(base.isNull() || overlay.isNull() || base.size() != overlay.size())
		return;
	base.detach();
	for(int y = 0; y < base.height(); ++y)
	{
		uchar * baseRow = base.scanLine(y);
		const uchar * overlayRow = overlay.constScanLine(y);
		for(int x = 0; x < base.width(); ++x)
		{
			const int offset = x * 4;
			const int baseAlpha = baseRow[offset + 3];
			const int overlayAlpha = overlayRow[offset + 3];
			if(baseAlpha == 0)
			{
				std::fill_n(baseRow + offset, 4, 0);
				continue;
			}
			if(overlayAlpha == 0)
				continue;
			for(int channel = 0; channel < 3; ++channel)
			{
				const double overlayPremultiplied = overlayRow[offset + channel] * overlayAlpha / 255.0;
				const double basePremultiplied =
					baseRow[offset + channel] * baseAlpha * (255 - overlayAlpha) / (255.0 * 255.0);
				baseRow[offset + channel] = static_cast<uchar>(std::clamp(
					(overlayPremultiplied + basePremultiplied) * 255.0 / baseAlpha + 0.5,
					0.0,
					255.0
				));
			}
		}
	}
	baseImage = std::move(base);
}
