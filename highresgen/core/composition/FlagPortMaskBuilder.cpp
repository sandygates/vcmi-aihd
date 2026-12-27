/*
 * FlagPortMaskBuilder.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "FlagPortMaskBuilder.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <optional>
#include <vector>

namespace
{
using BoundaryTemplate = std::array<std::array<bool, 14>, 7>;
using PoleTemplate = std::array<std::array<bool, 2>, 20>;

constexpr BoundaryTemplate boundaryA = {{
	{{false, false, false, false, false, false, false, false, false, true, true, true, true, true}},
	{{false, false, false, false, false, true, true, true, true, false, false, false, false, false}},
	{{false, true, true, true, true, false, false, false, false, false, false, false, false, false}},
	{{true, false, false, false, false, false, false, false, false, false, false, false, false, true}},
	{{false, true, true, true, true, false, false, false, false, false, false, false, false, false}},
	{{false, false, false, false, false, true, true, true, true, false, false, false, false, false}},
	{{false, false, false, false, false, false, false, false, false, true, true, true, true, true}},
}};

constexpr BoundaryTemplate boundaryB = {{
	{{false, false, false, false, false, false, false, false, false, false, true, true, true, true}},
	{{false, false, false, false, false, true, true, true, true, true, false, false, false, false}},
	{{false, true, true, true, true, false, false, false, false, false, false, false, false, false}},
	{{true, false, false, false, false, false, false, false, false, false, false, false, false, true}},
	{{false, true, true, true, true, false, false, false, false, false, false, false, false, false}},
	{{false, false, false, false, false, true, true, true, true, false, false, false, false, false}},
	{{false, false, false, false, false, false, false, false, false, true, true, true, true, true}},
}};

constexpr PoleTemplate poleTemplate = {{
	{{true, true}},
	{{true, true}},
	{{true, true}},
	{{false, true}},
	{{true, true}},
	{{true, true}},
	{{true, true}},
	{{false, true}},
	{{true, true}},
	{{true, true}},
	{{true, true}},
	{{true, true}},
	{{true, true}},
	{{true, true}},
	{{true, true}},
	{{true, true}},
	{{true, true}},
	{{true, true}},
	{{true, true}},
	{{true, true}},
}};

struct Component
{
	std::vector<QPoint> points;
	int minX = 0;
	int maxX = 0;
	int minY = 0;
	int maxY = 0;
	size_t area = 0;
};

struct BoundaryHit
{
	const BoundaryTemplate * pattern = nullptr;
	int x = 0;
	int y = 0;
	bool hasPole = false;
};

bool isBlack(const QImage & image, int x, int y)
{
	const QColor color = image.pixelColor(x, y);
	return color.red() < 16
		&& color.green() < 16
		&& color.blue() < 16
		&& color.alpha() == 255;
}

bool isPoleColor(const QImage & image, int x, int y)
{
	const QColor color = image.pixelColor(x, y);
	const int red = color.red();
	const int green = color.green();
	const int blue = color.blue();
	return color.alpha() == 255
		&& red >= 45
		&& red >= green
		&& green >= blue - 2
		&& blue < 190
		&& red - blue >= 20;
}

bool matchesBoundary(const QImage & image, int x, int y, const BoundaryTemplate & pattern)
{
	for(int row = 0; row < 7; ++row)
	{
		for(int column = 0; column < 14; ++column)
		{
			if(isBlack(image, x + column, y + 2 + row) != pattern[row][column])
				return false;
		}
	}
	return true;
}

bool matchesPole(const QImage & image, int x, int y)
{
	for(int row = 0; row < 20; ++row)
	{
		for(int column = 0; column < 2; ++column)
		{
			if(isPoleColor(image, x + column, y + row) != poleTemplate[row][column])
				return false;
		}
	}
	return true;
}

std::vector<BoundaryHit> findBoundaries(const QImage & source)
{
	std::vector<BoundaryHit> hits;
	for(const BoundaryTemplate * pattern : {&boundaryA, &boundaryB})
	{
		for(int y = 0; y < source.height() - 19; ++y)
		{
			for(int x = 0; x < source.width() - 15; ++x)
			{
				if(!matchesBoundary(source, x, y, *pattern))
					continue;
				const bool hasPole = matchesPole(source, x + 14, y);
				bool merged = false;
				for(BoundaryHit & existing : hits)
				{
					if(std::abs(existing.x - x) <= 4 && std::abs(existing.y - y) <= 4)
					{
						if(hasPole && !existing.hasPole)
							existing = BoundaryHit{pattern, x, y, true};
						merged = true;
						break;
					}
				}
				if(!merged)
					hits.push_back(BoundaryHit{pattern, x, y, hasPole});
			}
		}
	}
	return hits;
}

std::vector<Component> findRedComponents(
	const std::vector<uchar> & paletteIndices,
	int width,
	int height,
	int left,
	int top
)
{
	std::vector<uchar> visited(static_cast<size_t>(width) * height);
	std::vector<Component> components;
	for(int startY = 0; startY < height; ++startY)
	{
		for(int startX = 0; startX < width; ++startX)
		{
			const size_t start = static_cast<size_t>(startY) * width + startX;
			if(visited[start] || paletteIndices[start] != 5)
				continue;

			Component component;
			component.minX = startX;
			component.maxX = startX;
			component.minY = startY;
			component.maxY = startY;
			std::deque<size_t> queue{start};
			visited[start] = 1;
			for(size_t index = 0; index < queue.size(); ++index)
			{
				const size_t pixel = queue[index];
				const int x = pixel % width;
				const int y = pixel / width;
				component.points.emplace_back(x + left, y + top);
				component.minX = std::min(component.minX, x);
				component.maxX = std::max(component.maxX, x);
				component.minY = std::min(component.minY, y);
				component.maxY = std::max(component.maxY, y);

				const auto visit = [&](int neighborX, int neighborY)
				{
					if(neighborX < 0 || neighborY < 0 || neighborX >= width || neighborY >= height)
						return;
					const size_t neighbor = static_cast<size_t>(neighborY) * width + neighborX;
					if(visited[neighbor] || paletteIndices[neighbor] != 5)
						return;
					visited[neighbor] = 1;
					queue.push_back(neighbor);
				};
				visit(x - 1, y);
				visit(x + 1, y);
				visit(x, y - 1);
				visit(x, y + 1);
			}

			const int componentWidth = component.maxX - component.minX + 1;
			const int componentHeight = component.maxY - component.minY + 1;
			component.area = component.points.size();
			if(component.area >= 20
				&& componentWidth >= 8
				&& componentWidth <= 24
				&& componentHeight >= 3
				&& componentHeight <= 10)
			{
				components.push_back(std::move(component));
			}
		}
	}
	std::sort(
		components.begin(),
		components.end(),
		[](const Component & lhs, const Component & rhs)
		{
			return lhs.area > rhs.area;
		}
	);
	return components;
}

void markDilated(
	std::vector<uchar> & mask,
	const QImage & source,
	int x,
	int y,
	int radius
)
{
	for(int targetY = std::max(0, y - radius); targetY <= std::min(source.height() - 1, y + radius); ++targetY)
	{
		for(int targetX = std::max(0, x - radius); targetX <= std::min(source.width() - 1, x + radius); ++targetX)
		{
			if(source.pixelColor(targetX, targetY).alpha() > 0)
				mask[static_cast<size_t>(targetY) * source.width() + targetX] = 1;
		}
	}
}

void addFlagComponent(std::vector<uchar> & mask, const QImage & source, const Component & component)
{
	for(const QPoint & point : component.points)
	{
		mask[static_cast<size_t>(point.y()) * source.width() + point.x()] = 1;
		markDilated(mask, source, point.x(), point.y(), 2);
	}
}

void addTriangleBoundary(
	std::vector<uchar> & mask,
	const QImage & source,
	int x,
	int y,
	bool variantA
)
{
	const std::array<std::pair<int, int>, 7> intervalsA = {{
		{9, 13}, {5, 13}, {1, 13}, {0, 13}, {1, 13}, {5, 13}, {9, 13},
	}};
	const std::array<std::pair<int, int>, 7> intervalsB = {{
		{10, 13}, {5, 13}, {1, 13}, {0, 13}, {1, 13}, {5, 13}, {9, 13},
	}};
	const auto & intervals = variantA ? intervalsA : intervalsB;
	for(int row = 0; row < 7; ++row)
	{
		const auto & [left, right] = intervals[row];
		for(int column = left; column <= right; ++column)
			markDilated(mask, source, x + column, y + row, 2);
	}
}

bool distinctivePoleStripe(const QImage & image, int x, int y)
{
	if(x < 0 || y < 0 || x + 1 >= image.width() || y >= image.height())
		return false;

	QColor representative;
	int maximumAlpha = 0;
	for(int column = x; column <= x + 1; ++column)
	{
		const QColor color = image.pixelColor(column, y);
		if(color.alpha() > maximumAlpha)
		{
			representative = color;
			maximumAlpha = color.alpha();
		}
	}
	if(maximumAlpha < 128)
		return false;

	for(const auto & [left, right] : {
			std::pair{std::max(0, x - 2), x},
			std::pair{x + 2, std::min(image.width(), x + 4)}
		})
	{
		int count = 0;
		double red = 0.0;
		double green = 0.0;
		double blue = 0.0;
		for(int column = left; column < right; ++column)
		{
			const QColor color = image.pixelColor(column, y);
			if(color.alpha() < 128)
				continue;
			++count;
			red += color.red();
			green += color.green();
			blue += color.blue();
		}
		if(count == 0)
			return true;

		const double deltaRed = representative.red() - red / count;
		const double deltaGreen = representative.green() - green / count;
		const double deltaBlue = representative.blue() - blue / count;
		if(std::sqrt(deltaRed * deltaRed + deltaGreen * deltaGreen + deltaBlue * deltaBlue) > 28.0)
			return true;
	}
	return false;
}

std::vector<int> trackPole(const QImage & source, int poleX, int poleTop)
{
	std::vector<int> result;
	if(poleX < 0 || poleX + 1 >= source.width())
		return result;

	int start = -1;
	for(int y = std::max(0, poleTop); y < std::min(source.height(), poleTop + 10); ++y)
	{
		int run = 0;
		for(int candidate = y; candidate < std::min(source.height(), y + 6); ++candidate)
		{
			if(!distinctivePoleStripe(source, poleX, candidate))
				break;
			++run;
		}
		if(run >= 3)
		{
			start = y;
			break;
		}
	}
	if(start < 0)
		return result;

	for(int y = start; y < std::min(source.height(), start + 20); ++y)
	{
		if(!distinctivePoleStripe(source, poleX, y))
			break;
		result.push_back(y);
	}
	return result;
}

void dilateMask(const std::vector<uchar> & input, std::vector<uchar> & output, int width, int height, int radius)
{
	output.assign(input.size(), 0);
	for(int y = 0; y < height; ++y)
	{
		for(int x = 0; x < width; ++x)
		{
			if(input[static_cast<size_t>(y) * width + x] == 0)
				continue;
			for(int targetY = std::max(0, y - radius); targetY <= std::min(height - 1, y + radius); ++targetY)
			{
				for(int targetX = std::max(0, x - radius); targetX <= std::min(width - 1, x + radius); ++targetX)
					output[static_cast<size_t>(targetY) * width + targetX] = 1;
			}
		}
	}
}
}

namespace HighResFlagPortMaskBuilder
{
QImage build(
	const QImage & sourceImage,
	const std::vector<uchar> & paletteIndices,
	int width,
	int height,
	int left,
	int top,
	int frameIndex
)
{
	const QImage source = sourceImage.convertToFormat(QImage::Format_RGBA8888);
	if(source.isNull() || width <= 0 || height <= 0)
		return {};

	const bool hasPaletteIndices =
		paletteIndices.size() == static_cast<size_t>(width) * height;
	if(!paletteIndices.empty() && !hasPaletteIndices)
		return {};

	const size_t pixelCount = static_cast<size_t>(source.width()) * source.height();
	std::vector<uchar> mask(pixelCount);
	const std::vector<Component> components = hasPaletteIndices
		? findRedComponents(paletteIndices, width, height, left, top)
		: std::vector<Component>{};
	const std::vector<BoundaryHit> boundaries = findBoundaries(source);

	struct PoleCandidate
	{
		int poleX = -1;
		int poleTop = 0;
	};
	std::vector<PoleCandidate> poles;
	std::vector<bool> usedComponents(components.size(), false);
	for(const BoundaryHit & boundary : boundaries)
	{
		bool matchedComponent = false;
		for(size_t i = 0; i < components.size(); ++i)
		{
			if(usedComponents[i])
				continue;
			const Component & component = components[i];
			const int compLeft = component.minX + left;
			const int compRight = component.maxX + left;
			const int compTop = component.minY + top;
			const int compBottom = component.maxY + top;
			if(compRight >= boundary.x - 2
				&& compLeft <= boundary.x + 16
				&& compBottom >= boundary.y
				&& compTop <= boundary.y + 10)
			{
				addFlagComponent(mask, source, component);
				usedComponents[i] = true;
				matchedComponent = true;
			}
		}
		if(!matchedComponent)
		{
			addTriangleBoundary(
				mask,
				source,
				boundary.x,
				boundary.y,
				boundary.pattern == &boundaryA
			);
		}
		poles.push_back(PoleCandidate{boundary.x + 14, boundary.y - 2});
	}
	for(size_t i = 0; i < components.size(); ++i)
	{
		if(usedComponents[i])
			continue;
		const Component & component = components[i];
		addFlagComponent(mask, source, component);
		const int poleX = frameIndex == 53 ? 70 : component.maxX + left;
		const int poleTop = std::max(0, component.minY + top - 1) - 2;
		poles.push_back(PoleCandidate{poleX, poleTop});
	}

	std::vector<uchar> allPoleMask(pixelCount);
	bool anyPole = false;
	for(const PoleCandidate & pole : poles)
	{
		if(pole.poleX < 0)
			continue;
		std::vector<int> poleRows;
		const std::vector<int> detectedRows = trackPole(source, pole.poleX, pole.poleTop);
		if(!detectedRows.empty())
		{
			const int start = detectedRows.front();
			for(int y = start; y < std::min(source.height(), start + 20); ++y)
				poleRows.push_back(y);
		}
		else
		{
			const int start = std::max(0, pole.poleTop);
			for(int y = start; y < std::min(source.height(), start + 20); ++y)
				poleRows.push_back(y);
		}

		for(const int y : poleRows)
		{
			for(int x = pole.poleX; x < std::min(source.width(), pole.poleX + 2); ++x)
				allPoleMask[static_cast<size_t>(y) * source.width() + x] = 1;
		}
		if(!poleRows.empty())
		{
			anyPole = true;
			const std::array<int, 4> capRows = {{
				poleRows.front(),
				std::min(source.height() - 1, poleRows.front() + 1),
				std::max(0, poleRows.back() - 1),
				poleRows.back(),
			}};
			for(const int y : capRows)
			{
				for(int x = std::max(0, pole.poleX - 1); x < std::min(source.width(), pole.poleX + 3); ++x)
				{
					if(source.pixelColor(x, y).alpha() > 0)
						allPoleMask[static_cast<size_t>(y) * source.width() + x] = 1;
				}
			}
		}
	}

	if(anyPole)
	{
		for(size_t index = 0; index < pixelCount; ++index)
			mask[index] = mask[index] || allPoleMask[index];

		std::vector<uchar> touching;
		dilateMask(allPoleMask, touching, source.width(), source.height(), 1);
		std::vector<uchar> visited(pixelCount);
		for(int startY = 0; startY < source.height(); ++startY)
		{
			for(int startX = 0; startX < source.width(); ++startX)
			{
				const size_t start = static_cast<size_t>(startY) * source.width() + startX;
				if(visited[start]
					|| source.constScanLine(startY)[startX * 4 + 3] == 0
					|| mask[start])
				{
					continue;
				}

				std::vector<size_t> leftover{start};
				visited[start] = 1;
				bool touchesPole = false;
				for(size_t index = 0; index < leftover.size(); ++index)
				{
					const size_t pixel = leftover[index];
					const int x = pixel % source.width();
					const int y = pixel / source.width();
					touchesPole = touchesPole || touching[pixel] != 0;
					for(int targetY = std::max(0, y - 1); targetY <= std::min(source.height() - 1, y + 1); ++targetY)
					{
						for(int targetX = std::max(0, x - 1); targetX <= std::min(source.width() - 1, x + 1); ++targetX)
						{
							const size_t neighbor = static_cast<size_t>(targetY) * source.width() + targetX;
							if(visited[neighbor]
								|| source.constScanLine(targetY)[targetX * 4 + 3] == 0
								|| mask[neighbor])
							{
								continue;
							}
							visited[neighbor] = 1;
							leftover.push_back(neighbor);
						}
					}
				}
				if(leftover.size() > 8 || !touchesPole)
					continue;
				for(const size_t pixel : leftover)
					mask[pixel] = 1;
			}
		}
	}

	QImage result(source.size(), QImage::Format_RGBA8888);
	if(result.isNull())
		return {};
	result.fill(Qt::transparent);
	for(int y = 0; y < result.height(); ++y)
	{
		uchar * row = result.scanLine(y);
		for(int x = 0; x < result.width(); ++x)
		{
			if(mask[static_cast<size_t>(y) * result.width() + x] == 0)
				continue;
			row[x * 4 + 0] = 255;
			row[x * 4 + 1] = 255;
			row[x * 4 + 2] = 255;
			row[x * 4 + 3] = 255;
		}
	}
	return result;
}
}
