/*
 * H3ShadowCore.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace HighResH3Shadow
{
enum class Mode
{
	Off,
	Auto,
	Guide,
	Source,
	None,
};

struct BodyRect
{
	int x = 0;
	int y = 0;
	int width = 0;
	int height = 0;

	bool empty() const
	{
		return width <= 0 || height <= 0;
	}
};

struct ProjectionFit
{
	bool valid = false;
	double iou = 0.0;
	double kx = -0.30;
	double ky = 0.50;
	double tx = 0.0;
	double ty = -2.0;
	double groundY = 0.0;
	unsigned char coreAlpha = 128;
	size_t guideShadowPixels = 0;
};

inline Mode parseMode(std::string_view raw, Mode fallback = Mode::Off)
{
	std::string normalized;
	normalized.reserve(raw.size());
	for(const char ch : raw)
	{
		if(ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n')
			continue;
		if(ch >= 'A' && ch <= 'Z')
			normalized.push_back(static_cast<char>(ch - 'A' + 'a'));
		else
			normalized.push_back(ch);
	}
	if(normalized == "auto")
		return Mode::Auto;
	if(normalized == "guide")
		return Mode::Guide;
	if(normalized == "source")
		return Mode::Source;
	if(normalized == "none")
		return Mode::None;
	if(normalized == "off")
		return Mode::Off;
	return fallback;
}

inline const char * modeToString(Mode mode)
{
	switch(mode)
	{
	case Mode::Auto:
		return "auto";
	case Mode::Guide:
		return "guide";
	case Mode::Source:
		return "source";
	case Mode::None:
		return "none";
	case Mode::Off:
	default:
		return "off";
	}
}

inline bool isShadowPixel(const unsigned char * pixel)
{
	return pixel[3] > 0
		&& pixel[3] < 255
		&& pixel[0] == 0
		&& pixel[1] == 0
		&& pixel[2] == 0;
}

inline size_t countShadowPixelsRgba(
	const unsigned char * rgba,
	uint32_t width,
	uint32_t height
)
{
	if(rgba == nullptr || width == 0 || height == 0)
		return 0;
	const size_t pixelCount = static_cast<size_t>(width) * height;
	size_t count = 0;
	for(size_t i = 0; i < pixelCount; ++i)
	{
		if(isShadowPixel(rgba + i * 4))
			++count;
	}
	return count;
}

inline size_t stripShadowRgba(
	unsigned char * rgba,
	uint32_t width,
	uint32_t height
)
{
	if(rgba == nullptr || width == 0 || height == 0)
		return 0;
	const size_t pixelCount = static_cast<size_t>(width) * height;
	size_t stripped = 0;
	for(size_t i = 0; i < pixelCount; ++i)
	{
		unsigned char * px = rgba + i * 4;
		if(isShadowPixel(px))
		{
			px[0] = 0;
			px[1] = 0;
			px[2] = 0;
			px[3] = 0;
			++stripped;
		}
	}
	return stripped;
}

inline BodyRect alphaBoundsRgba(
	const unsigned char * rgba,
	uint32_t width,
	uint32_t height,
	unsigned char threshold
)
{
	if(rgba == nullptr || width == 0 || height == 0)
		return {};
	int minX = static_cast<int>(width);
	int minY = static_cast<int>(height);
	int maxX = -1;
	int maxY = -1;
	for(uint32_t y = 0; y < height; ++y)
	{
		for(uint32_t x = 0; x < width; ++x)
		{
			const size_t offset = (static_cast<size_t>(y) * width + x) * 4;
			if(rgba[offset + 3] <= threshold)
				continue;
			minX = std::min(minX, static_cast<int>(x));
			minY = std::min(minY, static_cast<int>(y));
			maxX = std::max(maxX, static_cast<int>(x));
			maxY = std::max(maxY, static_cast<int>(y));
		}
	}
	if(maxX < minX || maxY < minY)
		return {};
	return {minX, minY, maxX - minX + 1, maxY - minY + 1};
}

inline BodyRect uniteBodyRects(const BodyRect & first, const BodyRect & second)
{
	if(first.empty())
		return second;
	if(second.empty())
		return first;
	const int left = std::min(first.x, second.x);
	const int top = std::min(first.y, second.y);
	const int right = std::max(first.x + first.width, second.x + second.width);
	const int bottom = std::max(first.y + first.height, second.y + second.height);
	return {left, top, right - left, bottom - top};
}

/// Finds the opaque creature body bounding box, filtering small detached specks.
inline BodyRect findCreatureBodyBoundsRgba(
	const unsigned char * rgba,
	uint32_t width,
	uint32_t height
)
{
	// H3 DEF sprites encode shadows with alpha 64/128 and creature pixels with alpha 255.
	unsigned char threshold = 200;
	BodyRect bounds = alphaBoundsRgba(rgba, width, height, threshold);
	if(bounds.empty())
	{
		threshold = 16;
		bounds = alphaBoundsRgba(rgba, width, height, threshold);
	}
	if(bounds.empty())
	{
		threshold = 0;
		bounds = alphaBoundsRgba(rgba, width, height, threshold);
	}
	if(bounds.empty())
		return {};

	struct Component
	{
		size_t area = 0;
		BodyRect rect;
	};

	std::vector<unsigned char> visited(
		static_cast<size_t>(bounds.width) * bounds.height,
		0
	);
	std::vector<Component> components;
	size_t largestArea = 0;
	BodyRect largestRect;
	std::vector<size_t> pending;

	for(int y = 0; y < bounds.height; ++y)
	{
		for(int x = 0; x < bounds.width; ++x)
		{
			const size_t start = static_cast<size_t>(y) * bounds.width + x;
			if(visited[start] != 0)
				continue;
			const size_t imageOffset =
				(static_cast<size_t>(bounds.y + y) * width
					+ static_cast<size_t>(bounds.x + x)) * 4;
			if(rgba[imageOffset + 3] <= threshold)
				continue;

			size_t area = 0;
			int minX = bounds.x + x;
			int minY = bounds.y + y;
			int maxX = minX;
			int maxY = minY;
			pending.clear();
			pending.push_back(start);
			visited[start] = 1;
			while(!pending.empty())
			{
				const size_t pos = pending.back();
				pending.pop_back();
				const int px = static_cast<int>(pos % bounds.width);
				const int py = static_cast<int>(pos / bounds.width);
				const int ix = bounds.x + px;
				const int iy = bounds.y + py;
				minX = std::min(minX, ix);
				minY = std::min(minY, iy);
				maxX = std::max(maxX, ix);
				maxY = std::max(maxY, iy);
				++area;

				for(int dy = -1; dy <= 1; ++dy)
				{
					for(int dx = -1; dx <= 1; ++dx)
					{
						if(dx == 0 && dy == 0)
							continue;
						const int nx = px + dx;
						const int ny = py + dy;
						if(nx < 0 || nx >= bounds.width
							|| ny < 0 || ny >= bounds.height)
							continue;
						const size_t next =
							static_cast<size_t>(ny) * bounds.width + nx;
						if(visited[next] != 0)
							continue;
						const size_t nextOffset =
							(static_cast<size_t>(bounds.y + ny) * width
								+ static_cast<size_t>(bounds.x + nx)) * 4;
						if(rgba[nextOffset + 3] <= threshold)
							continue;
						visited[next] = 1;
						pending.push_back(next);
					}
				}
			}

			const BodyRect rect{
				minX,
				minY,
				maxX - minX + 1,
				maxY - minY + 1,
			};
			components.push_back({area, rect});
			if(area > largestArea)
			{
				largestArea = area;
				largestRect = rect;
			}
		}
	}

	const size_t minimumArea = std::max<size_t>(4, largestArea / 20);
	BodyRect combined;
	for(const Component & component : components)
	{
		if(component.area >= minimumArea)
			combined = uniteBodyRects(combined, component.rect);
	}
	return combined.empty() ? largestRect : combined;
}

/// Fits a planar ground-shadow projection from a guide frame's body and H3 shadow.
inline ProjectionFit fitProjectionRgba(
	const unsigned char * guideRgba,
	uint32_t width,
	uint32_t height
)
{
	ProjectionFit fit;
	if(guideRgba == nullptr || width == 0 || height == 0)
		return fit;

	const BodyRect bodyRect = findCreatureBodyBoundsRgba(guideRgba, width, height);
	if(bodyRect.empty())
		return fit;

	const int w = static_cast<int>(width);
	const int hImg = static_cast<int>(height);
	const size_t pixelCount = static_cast<size_t>(w) * hImg;
	std::vector<unsigned char> oldBody(pixelCount, 0);
	std::vector<unsigned char> origShadow(pixelCount, 0);
	std::vector<int> shadowRowCounts(static_cast<size_t>(hImg), 0);
	size_t shadowPixels = 0;
	unsigned char maxShadowAlpha = 0;
	for(int y = 0; y < hImg; ++y)
	{
		int rowCount = 0;
		for(int x = 0; x < w; ++x)
		{
			const size_t idx = static_cast<size_t>(y) * w + x;
			const unsigned char * px = guideRgba + idx * 4;
			if(isShadowPixel(px))
			{
				origShadow[idx] = 1;
				maxShadowAlpha = std::max(maxShadowAlpha, px[3]);
				++rowCount;
				++shadowPixels;
			}
			else if(px[3] >= 250)
			{
				oldBody[idx] = 1;
			}
		}
		shadowRowCounts[static_cast<size_t>(y)] = rowCount;
	}
	fit.guideShadowPixels = shadowPixels;
	fit.groundY = static_cast<double>(bodyRect.y + bodyRect.height);
	if(shadowPixels == 0 || maxShadowAlpha == 0)
		return fit;

	const double groundY = fit.groundY;
	const auto evaluateIoU = [&](double kx, double ky, double tx, double ty)
	{
		if(ky <= 0.08)
			return 0.0;
		const double invKy = 1.0 / ky;
		int intersectionCount = 0;
		int unionCount = 0;
		for(int y = 0; y < hImg; ++y)
		{
			const double h = (groundY + ty - static_cast<double>(y)) * invKy;
			const int srcY = static_cast<int>(std::lround(groundY - h));
			if(h < -1.0 || srcY < 0 || srcY >= hImg)
			{
				unionCount += shadowRowCounts[static_cast<size_t>(y)];
				continue;
			}
			const int xShift = static_cast<int>(std::lround(-tx - kx * h));
			const size_t rowOffset = static_cast<size_t>(y) * w;
			const size_t srcRowOffset = static_cast<size_t>(srcY) * w;
			for(int x = 0; x < w; ++x)
			{
				const size_t idx = rowOffset + static_cast<size_t>(x);
				if(oldBody[idx] != 0)
					continue;
				const int srcX = x + xShift;
				const bool projected =
					srcX >= 0
					&& srcX < w
					&& oldBody[srcRowOffset + static_cast<size_t>(srcX)] != 0;
				const bool truth = origShadow[idx] != 0;
				if(projected && truth)
				{
					++intersectionCount;
					++unionCount;
				}
				else if(projected || truth)
				{
					++unionCount;
				}
			}
		}
		return unionCount > 0
			? static_cast<double>(intersectionCount) / static_cast<double>(unionCount)
			: 0.0;
	};

	double bestIoU = -1.0;
	double bestKx = -0.30;
	double bestKy = 0.50;
	double bestTx = 0.0;
	double bestTy = -2.0;

	static constexpr std::array<double, 5> coarseKx{
		-0.45, -0.375, -0.30, -0.225, -0.15
	};
	static constexpr std::array<double, 5> coarseKy{
		0.35, 0.425, 0.50, 0.575, 0.65
	};
	static constexpr std::array<double, 5> coarseTx{
		-4.0, -2.0, 0.0, 2.0, 4.0
	};
	static constexpr std::array<double, 5> coarseTy{
		-6.0, -4.0, -2.0, 0.0, 2.0
	};
	for(const double kx : coarseKx)
	{
		for(const double ky : coarseKy)
		{
			for(const double tx : coarseTx)
			{
				for(const double ty : coarseTy)
				{
					const double iou = evaluateIoU(kx, ky, tx, ty);
					if(iou > bestIoU)
					{
						bestIoU = iou;
						bestKx = kx;
						bestKy = ky;
						bestTx = tx;
						bestTy = ty;
					}
				}
			}
		}
	}

	const double centerKx = bestKx;
	const double centerKy = bestKy;
	const double centerTx = bestTx;
	const double centerTy = bestTy;
	static constexpr std::array<double, 5> fineOffsets{-2.0, -1.0, 0.0, 1.0, 2.0};
	for(const double okx : fineOffsets)
	{
		const double kx = std::clamp(centerKx + okx * 0.025, -0.65, -0.05);
		for(const double oky : fineOffsets)
		{
			const double ky = std::clamp(centerKy + oky * 0.025, 0.15, 0.85);
			for(const double otx : fineOffsets)
			{
				const double tx = centerTx + otx * 0.75;
				for(const double oty : fineOffsets)
				{
					const double ty = centerTy + oty * 0.75;
					const double iou = evaluateIoU(kx, ky, tx, ty);
					if(iou > bestIoU)
					{
						bestIoU = iou;
						bestKx = kx;
						bestKy = ky;
						bestTx = tx;
						bestTy = ty;
					}
				}
			}
		}
	}

	fit.iou = bestIoU;
	fit.kx = bestKx;
	fit.ky = bestKy;
	fit.tx = bestTx;
	fit.ty = bestTy;
	fit.coreAlpha = maxShadowAlpha;
	fit.valid = bestIoU >= 0.55;
	return fit;
}

/// Projects the foreground silhouette onto the ground plane using fitted parameters.
inline bool renderProjectedShadowRgba(
	const unsigned char * fgRgba,
	uint32_t width,
	uint32_t height,
	const ProjectionFit & fit,
	double outputGroundY,
	double scaleX,
	double scaleY,
	std::vector<unsigned char> & shadowAlpha
)
{
	if(fgRgba == nullptr || !fit.valid || fit.ky <= 0.08 || width == 0 || height == 0)
		return false;

	const int w = static_cast<int>(width);
	const int hImg = static_cast<int>(height);
	const size_t pixelCount = static_cast<size_t>(w) * hImg;
	bool hasForeground = false;
	for(size_t i = 0; i < pixelCount; ++i)
	{
		if(fgRgba[i * 4 + 3] > 0)
		{
			hasForeground = true;
			break;
		}
	}
	if(!hasForeground)
		return false;

	const auto sampleAlpha = [&](int x, int y) -> float
	{
		if(x < 0 || x >= w || y < 0 || y >= hImg)
			return 0.0f;
		return static_cast<float>(
			fgRgba[(static_cast<size_t>(y) * w + x) * 4 + 3]
		) / 255.0f;
	};

	std::vector<float> rawShadow(pixelCount, 0.0f);
	const double invKy = 1.0 / fit.ky;
	const double scaledTx = fit.tx * scaleX;
	const double scaledTy = fit.ty * scaleY;
	const float coreAlpha = static_cast<float>(fit.coreAlpha);

	for(int oy = 0; oy < hImg; ++oy)
	{
		const double h = (outputGroundY + scaledTy - static_cast<double>(oy)) * invKy;
		if(h < -scaleY)
			continue;
		const double srcY = outputGroundY - h;
		if(srcY < -1.0 || srcY >= static_cast<double>(hImg))
			continue;
		const int y0 = static_cast<int>(std::floor(srcY));
		const float fy = static_cast<float>(srcY - static_cast<double>(y0));
		const double xShift = -scaledTx - fit.kx * h;
		const size_t rowOffset = static_cast<size_t>(oy) * w;
		for(int ox = 0; ox < w; ++ox)
		{
			const double srcX = static_cast<double>(ox) + xShift;
			if(srcX < -1.0 || srcX >= static_cast<double>(w))
				continue;
			const int x0 = static_cast<int>(std::floor(srcX));
			const float fx = static_cast<float>(srcX - static_cast<double>(x0));
			const float a00 = sampleAlpha(x0, y0);
			const float a10 = sampleAlpha(x0 + 1, y0);
			const float a01 = sampleAlpha(x0, y0 + 1);
			const float a11 = sampleAlpha(x0 + 1, y0 + 1);
			const float sampled =
				(a00 * (1.0f - fx) + a10 * fx) * (1.0f - fy)
				+ (a01 * (1.0f - fx) + a11 * fx) * fy;
			rawShadow[rowOffset + static_cast<size_t>(ox)] = sampled * coreAlpha;
		}
	}

	const double minScale = std::min(scaleX, scaleY);
	if(minScale > 1.0)
	{
		const double sigma = 0.38 * minScale;
		const int radius = std::max(1, static_cast<int>(std::ceil(sigma * 2.5)));
		std::vector<float> kernel(static_cast<size_t>(radius * 2 + 1), 0.0f);
		float weightSum = 0.0f;
		const double invTwoSigmaSq = 1.0 / (2.0 * sigma * sigma);
		for(int k = -radius; k <= radius; ++k)
		{
			const float wt = static_cast<float>(
				std::exp(-static_cast<double>(k * k) * invTwoSigmaSq)
			);
			kernel[static_cast<size_t>(k + radius)] = wt;
			weightSum += wt;
		}
		for(float & wt : kernel)
			wt /= weightSum;

		std::vector<float> horiz(pixelCount, 0.0f);
		for(int y = 0; y < hImg; ++y)
		{
			const size_t rowOffset = static_cast<size_t>(y) * w;
			for(int x = 0; x < w; ++x)
			{
				float sum = 0.0f;
				for(int k = -radius; k <= radius; ++k)
				{
					const int sx = x + k;
					if(sx >= 0 && sx < w)
					{
						sum += rawShadow[rowOffset + static_cast<size_t>(sx)]
							* kernel[static_cast<size_t>(k + radius)];
					}
				}
				horiz[rowOffset + static_cast<size_t>(x)] = sum;
			}
		}

		shadowAlpha.resize(pixelCount);
		for(int y = 0; y < hImg; ++y)
		{
			const size_t rowOffset = static_cast<size_t>(y) * w;
			for(int x = 0; x < w; ++x)
			{
				float sum = 0.0f;
				for(int k = -radius; k <= radius; ++k)
				{
					const int sy = y + k;
					if(sy >= 0 && sy < hImg)
					{
						sum += horiz[static_cast<size_t>(sy) * w + static_cast<size_t>(x)]
							* kernel[static_cast<size_t>(k + radius)];
					}
				}
				shadowAlpha[rowOffset + static_cast<size_t>(x)] =
					static_cast<unsigned char>(
						std::clamp(
							std::lround(static_cast<double>(sum)),
							0L,
							static_cast<long>(fit.coreAlpha)
						)
					);
			}
		}
		return true;
	}

	shadowAlpha.resize(pixelCount);
	for(size_t i = 0; i < pixelCount; ++i)
	{
		shadowAlpha[i] = static_cast<unsigned char>(
			std::clamp(
				std::lround(static_cast<double>(rawShadow[i])),
				0L,
				static_cast<long>(fit.coreAlpha)
			)
		);
	}
	return true;
}

/// Extracts H3 guide shadow alpha and dilates two rings into opaque guide body to close seams.
inline bool extractSeamDilatedGuideShadowRgba(
	const unsigned char * guideRgba,
	uint32_t width,
	uint32_t height,
	std::vector<unsigned char> & shadowAlpha
)
{
	if(guideRgba == nullptr || width == 0 || height == 0)
		return false;
	const size_t pixelCount = static_cast<size_t>(width) * height;
	shadowAlpha.assign(pixelCount, 0);
	std::vector<unsigned char> guideBody(pixelCount, 0);
	bool hasShadow = false;
	for(size_t i = 0; i < pixelCount; ++i)
	{
		const unsigned char * px = guideRgba + i * 4;
		if(isShadowPixel(px))
		{
			shadowAlpha[i] = px[3];
			hasShadow = true;
		}
		else if(px[3] >= 250)
		{
			guideBody[i] = 1;
		}
	}
	if(!hasShadow)
		return false;

	constexpr int seamIterations = 2;
	for(int iter = 0; iter < seamIterations; ++iter)
	{
		std::vector<unsigned char> next = shadowAlpha;
		for(uint32_t y = 0; y < height; ++y)
		{
			for(uint32_t x = 0; x < width; ++x)
			{
				const size_t idx = static_cast<size_t>(y) * width + x;
				if(shadowAlpha[idx] != 0 || guideBody[idx] == 0)
					continue;
				unsigned char maxNeighbor = 0;
				for(int dy = -1; dy <= 1; ++dy)
				{
					const int ny = static_cast<int>(y) + dy;
					if(ny < 0 || ny >= static_cast<int>(height))
						continue;
					for(int dx = -1; dx <= 1; ++dx)
					{
						if(dx == 0 && dy == 0)
							continue;
						const int nx = static_cast<int>(x) + dx;
						if(nx < 0 || nx >= static_cast<int>(width))
							continue;
						maxNeighbor = std::max(
							maxNeighbor,
							shadowAlpha[static_cast<size_t>(ny) * width + nx]
						);
					}
				}
				if(maxNeighbor != 0)
					next[idx] = maxNeighbor;
			}
		}
		shadowAlpha = std::move(next);
	}
	return true;
}

/// Composites a pure-black shadow alpha mask underneath an RGBA foreground image.
inline void blendShadowUnderRgba(
	unsigned char * outputRgba,
	uint32_t width,
	uint32_t height,
	const std::vector<unsigned char> & shadowAlpha
)
{
	if(outputRgba == nullptr || width == 0 || height == 0)
		return;
	const size_t pixelCount = static_cast<size_t>(width) * height;
	if(shadowAlpha.size() != pixelCount)
		return;
	for(size_t i = 0; i < pixelCount; ++i)
	{
		const unsigned char shadowA = shadowAlpha[i];
		if(shadowA == 0)
			continue;
		const size_t offset = i * 4;
		const unsigned char fgA = outputRgba[offset + 3];
		if(fgA == 255)
			continue;
		if(fgA == 0)
		{
			outputRgba[offset + 0] = 0;
			outputRgba[offset + 1] = 0;
			outputRgba[offset + 2] = 0;
			outputRgba[offset + 3] = shadowA;
			continue;
		}
		const double fgAlpha = static_cast<double>(fgA) / 255.0;
		const double shAlpha = static_cast<double>(shadowA) / 255.0;
		const double outAlpha = fgAlpha + shAlpha * (1.0 - fgAlpha);
		const double colorScale = fgAlpha / outAlpha;
		outputRgba[offset + 0] = static_cast<unsigned char>(
			std::clamp(std::lround(outputRgba[offset + 0] * colorScale), 0L, 255L)
		);
		outputRgba[offset + 1] = static_cast<unsigned char>(
			std::clamp(std::lround(outputRgba[offset + 1] * colorScale), 0L, 255L)
		);
		outputRgba[offset + 2] = static_cast<unsigned char>(
			std::clamp(std::lround(outputRgba[offset + 2] * colorScale), 0L, 255L)
		);
		outputRgba[offset + 3] = static_cast<unsigned char>(
			std::clamp(std::lround(outAlpha * 255.0), 0L, 255L)
		);
	}
}
}
