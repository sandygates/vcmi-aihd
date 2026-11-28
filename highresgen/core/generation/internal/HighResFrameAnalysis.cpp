/*
 * HighResFrameAnalysis.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "HighResGenerationInternal.h"
#include "../../composition/InterfaceKeying.h"
#include "../../resources/AnimationFrameMapping.h"
#include "../../../../lib/VCMIDirs.h"
#include "../../../../client/filters/xBRZ/xbrz.h"

#pragma push_macro("emit")
#undef emit
#include "../../../../lib/CCreatureHandler.h"
#include "../../../../lib/GameLibrary.h"
#pragma pop_macro("emit")

#include <QCryptographicHash>
#include <QPainter>

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <vector>

namespace HighResGenerationInternal
{
QRect alphaBoundingRect(const QImage & image)
{
	const QImage source = image.convertToFormat(QImage::Format_RGBA8888);
	if(source.isNull())
		return {};

	int left = source.width();
	int top = source.height();
	int right = -1;
	int bottom = -1;
	for(int y = 0; y < source.height(); ++y)
	{
		const uchar * row = source.constScanLine(y);
		for(int x = 0; x < source.width(); ++x)
		{
			if(row[x * 4 + 3] == 0)
				continue;
			left = std::min(left, x);
			top = std::min(top, y);
			right = std::max(right, x);
			bottom = std::max(bottom, y);
		}
	}
	return right >= left && bottom >= top
		? QRect(QPoint(left, top), QPoint(right, bottom))
		: QRect();
}
namespace
{
struct NormalizedFrameMask
{
	std::array<uchar, 48 * 48> pixels{};
};

NormalizedFrameMask normalizedFrameMask(const QImage & image)
{
	NormalizedFrameMask result;
	const QImage source = image.convertToFormat(QImage::Format_RGBA8888);
	const QRect bounds = alphaBoundingRect(source);
	if(bounds.isEmpty())
		return result;

	const QImage scaled = source.copy(bounds).scaled(
		48,
		48,
		Qt::KeepAspectRatio,
		Qt::SmoothTransformation
	);
	if(scaled.isNull())
		return result;

	QImage normalized(QSize(48, 48), QImage::Format_RGBA8888);
	if(normalized.isNull())
		return result;
	normalized.fill(Qt::transparent);
	{
		QPainter painter(&normalized);
		painter.setCompositionMode(QPainter::CompositionMode_Source);
		painter.drawImage(
			QPoint((48 - scaled.width()) / 2, 48 - scaled.height()),
			scaled
		);
	}

	for(int y = 0; y < normalized.height(); ++y)
	{
		const uchar * row = normalized.constScanLine(y);
		for(int x = 0; x < normalized.width(); ++x)
			result.pixels[static_cast<size_t>(y) * 48 + x] = row[x * 4 + 3];
	}
	return result;
}

double normalizedMaskDistance(const NormalizedFrameMask & lhs, const NormalizedFrameMask & rhs)
{
	size_t intersection = 0;
	size_t unionSize = 0;
	for(size_t index = 0; index < lhs.pixels.size(); ++index)
	{
		const bool lhsSet = lhs.pixels[index] > 8;
		const bool rhsSet = rhs.pixels[index] > 8;
		intersection += lhsSet && rhsSet;
		unionSize += lhsSet || rhsSet;
	}
	return unionSize > 0 ? 1.0 - static_cast<double>(intersection) / unionSize : 1.0;
}

NormalizedFrameMask flippedNormalizedMask(const NormalizedFrameMask & mask)
{
	NormalizedFrameMask result;
	for(size_t y = 0; y < 48; ++y)
	{
		for(size_t x = 0; x < 48; ++x)
			result.pixels[y * 48 + x] = mask.pixels[y * 48 + (47 - x)];
	}
	return result;
}

double positionedFrameColorDistance(const QImage & targetImage, const QImage & sourceImage, bool horizontalFlip)
{
	const QImage target = targetImage.convertToFormat(QImage::Format_RGBA8888);
	QImage source = sourceImage.convertToFormat(QImage::Format_RGBA8888);
	if(horizontalFlip)
		source = source.mirrored(true, false);

	const QRect sourceBounds = alphaBoundingRect(source);
	const QRect targetBounds = alphaBoundingRect(target);
	if(sourceBounds.isEmpty() || targetBounds.isEmpty())
		return std::numeric_limits<double>::infinity();

	QImage placed(target.size(), QImage::Format_RGBA8888);
	if(placed.isNull())
		return std::numeric_limits<double>::infinity();
	placed.fill(Qt::transparent);

	const QImage resized = source.copy(sourceBounds).scaled(
		targetBounds.size(),
		Qt::KeepAspectRatio,
		Qt::SmoothTransformation
	);
	if(resized.isNull())
		return std::numeric_limits<double>::infinity();

	{
		QPainter painter(&placed);
		painter.setCompositionMode(QPainter::CompositionMode_Source);
		painter.drawImage(
			QPoint(
				targetBounds.x() + (targetBounds.width() - resized.width()) / 2,
				targetBounds.bottom() - resized.height() + 1
			),
			resized
		);
	}

	double alphaDifference = 0.0;
	double colorDifference = 0.0;
	double visibleWeight = 0.0;
	for(int y = 0; y < target.height(); ++y)
	{
		const uchar * targetRow = target.constScanLine(y);
		const uchar * sourceRow = placed.constScanLine(y);
		for(int x = 0; x < target.width(); ++x)
		{
			const uchar targetAlpha = targetRow[x * 4 + 3];
			const uchar sourceAlpha = sourceRow[x * 4 + 3];
			const double weight = std::max(targetAlpha, sourceAlpha) / 255.0;
			visibleWeight += weight;
			alphaDifference += std::abs(targetAlpha - sourceAlpha) / 255.0;
			for(size_t channel = 0; channel < 3; ++channel)
				colorDifference += std::abs(targetRow[x * 4 + channel] - sourceRow[x * 4 + channel]) / 255.0 * weight;
		}
	}
	if(visibleWeight <= 0.0)
		return 1.0;
	return 0.45 * alphaDifference / visibleWeight + colorDifference / (visibleWeight * 3.0);
}

// H3 creature DEF groups 0, 1 and 2 are MOVING, MOUSEON and HOLDING.
constexpr std::array<std::pair<size_t, double>, 3> adventureSourceGroups = {{
	{0, 0.0},
	{1, 0.02},
	{2, 0.03}
}};

QRect alphaComponentBounds(const QImage & source)
{
	const QImage image = source.convertToFormat(QImage::Format_RGBA8888);
	const QRect bounds = alphaBoundingRect(image);
	if(bounds.isEmpty())
		return {};

	std::vector<uint8_t> visited(static_cast<size_t>(bounds.width()) * bounds.height());
	size_t largestArea = 0;
	QRect largestBounds;
	for(int y = 0; y < bounds.height(); ++y)
	{
		for(int x = 0; x < bounds.width(); ++x)
		{
			const size_t start = static_cast<size_t>(y) * bounds.width() + x;
			if(visited[start] != 0)
				continue;
			const int imageX = bounds.x() + x;
			const int imageY = bounds.y() + y;
			if(image.constScanLine(imageY)[imageX * 4 + 3] <= 8)
				continue;

			size_t area = 0;
			QRect componentBounds;
			std::vector<size_t> pending{start};
			visited[start] = 1;
			while(!pending.empty())
			{
				const size_t position = pending.back();
				pending.pop_back();
				const int positionX = static_cast<int>(position % bounds.width());
				const int positionY = static_cast<int>(position / bounds.width());
				const QRect pixelBounds(bounds.x() + positionX, bounds.y() + positionY, 1, 1);
				componentBounds = componentBounds.isNull()
					? pixelBounds
					: componentBounds.united(pixelBounds);
				++area;

				for(const QPoint & offset : {QPoint(-1, 0), QPoint(1, 0), QPoint(0, -1), QPoint(0, 1)})
				{
					const int nextX = positionX + offset.x();
					const int nextY = positionY + offset.y();
					if(nextX < 0 || nextX >= bounds.width() || nextY < 0 || nextY >= bounds.height())
						continue;
					const size_t next = static_cast<size_t>(nextY) * bounds.width() + nextX;
					if(visited[next] != 0)
						continue;
					const int imageNextX = bounds.x() + nextX;
					const int imageNextY = bounds.y() + nextY;
					if(image.constScanLine(imageNextY)[imageNextX * 4 + 3] <= 8)
						continue;
					visited[next] = 1;
					pending.push_back(next);
				}
			}
			if(area > largestArea)
			{
				largestArea = area;
				largestBounds = componentBounds;
			}
		}
	}
	return largestBounds.isEmpty() ? bounds : largestBounds;
}

struct FactionBackgroundFrame
{
	const QImage * source = nullptr;
	const QImage * guide = nullptr;
};

QImage buildModalBackground(const std::vector<FactionBackgroundFrame> & frames)
{
	if(frames.empty() || !frames.front().source || frames.front().source->isNull())
		return {};

	const QSize size = frames.front().source->size();
	if(std::any_of(
		frames.begin(),
		frames.end(),
		[&size](const FactionBackgroundFrame & frame)
		{
			return !frame.source
				|| !frame.guide
				|| frame.source->isNull()
				|| frame.source->size() != size;
		}
	))
	{
		return {};
	}

	std::vector<QImage> guideMasks;
	guideMasks.reserve(frames.size());
	for(const FactionBackgroundFrame & frame : frames)
	{
		if(!frame.guide || frame.guide->isNull())
			return {};
		guideMasks.push_back(InterfaceKeying::buildGuideAlphaMask(*frame.source, *frame.guide));
		if(guideMasks.back().isNull() || guideMasks.back().size() != size)
			return {};
	}

	constexpr int colorBits = 4;
	constexpr int colorLevels = 1 << colorBits;
	constexpr int colorBins = colorLevels * colorLevels * colorLevels;
	constexpr int channelShift = 8 - colorBits;
	constexpr int minimumMatchingFrames = 2;
	const int width = size.width();
	const int height = size.height();
	QImage result(size, QImage::Format_RGBA8888);
	if(result.isNull())
		return {};
	result.fill(Qt::transparent);

	for(int y = 0; y < height; ++y)
	{
		uchar * resultRow = result.scanLine(y);
		for(int x = 0; x < width; ++x)
		{
			std::array<quint16, colorBins> counts{};
			for(size_t frameIndex = 0; frameIndex < frames.size(); ++frameIndex)
			{
				const uchar * guideRow = guideMasks[frameIndex].constScanLine(y);
				if(guideRow[x * 4 + 3] != 0)
					continue;
				const uchar * row = frames[frameIndex].source->constScanLine(y);
				const int bin =
					((row[x * 4] >> channelShift) * colorLevels + (row[x * 4 + 1] >> channelShift)) * colorLevels
					+ (row[x * 4 + 2] >> channelShift);
				++counts[bin];
			}

			const auto modal = std::max_element(counts.begin(), counts.end());
			if(*modal < minimumMatchingFrames)
				continue;
			const int modalBin = static_cast<int>(std::distance(counts.begin(), modal));
			std::array<std::vector<uchar>, 3> channelValues;
			for(size_t frameIndex = 0; frameIndex < frames.size(); ++frameIndex)
			{
				const uchar * guideRow = guideMasks[frameIndex].constScanLine(y);
				if(guideRow[x * 4 + 3] != 0)
					continue;
				const uchar * row = frames[frameIndex].source->constScanLine(y);
				const int bin =
					((row[x * 4] >> channelShift) * colorLevels + (row[x * 4 + 1] >> channelShift)) * colorLevels
					+ (row[x * 4 + 2] >> channelShift);
				if(bin != modalBin)
					continue;
				for(int channel = 0; channel < 3; ++channel)
					channelValues[channel].push_back(row[x * 4 + channel]);
			}
			if(channelValues[0].empty())
				continue;

			for(int channel = 0; channel < 3; ++channel)
			{
				std::vector<uchar> & values = channelValues[channel];
				const size_t middle = values.size() / 2;
				std::nth_element(values.begin(), values.begin() + middle, values.end());
				if(values.size() % 2 == 0)
				{
					const uchar upper = values[middle];
					const uchar lower = *std::max_element(values.begin(), values.begin() + middle);
					resultRow[x * 4 + channel] = static_cast<uchar>((static_cast<int>(lower) + upper) / 2);
				}
				else
				{
					resultRow[x * 4 + channel] = values[middle];
				}
			}
			resultRow[x * 4 + 3] = 255;
		}
	}
	return result;
}
}
AdventureFrameMapping mapAdventureFrames(
	const std::map<size_t, std::vector<QImage>> & targetFrames,
	const std::vector<std::pair<size_t, size_t>> & targetOrder,
	const std::map<size_t, std::vector<QImage>> & sourceFrames,
	std::optional<bool> horizontalFlipOverride
)
{
	AdventureFrameMapping result;
	result.frames.resize(targetOrder.size());

	std::map<QByteArray, size_t> hashCounts;
	for(const auto & [group, frame] : targetOrder)
		++hashCounts[frameContentHash(targetFrames.at(group).at(frame))];
	if(hashCounts.empty())
		return result;

	const auto modal = std::max_element(
		hashCounts.begin(),
		hashCounts.end(),
		[](const auto & lhs, const auto & rhs)
		{
			return lhs.second < rhs.second;
		}
	);

	std::map<QByteArray, std::vector<size_t>> targetIndicesByHash;
	std::vector<QByteArray> activeHashes;
	std::vector<NormalizedFrameMask> targetMasks;
	for(size_t index = 0; index < targetOrder.size(); ++index)
	{
		const auto & [group, frame] = targetOrder[index];
		const QImage & image = targetFrames.at(group).at(frame);
		const QByteArray hash = frameContentHash(image);
		if(hash == modal->first)
			continue;

		auto [targetIndices, inserted] = targetIndicesByHash.try_emplace(hash);
		if(inserted)
		{
			activeHashes.push_back(hash);
			targetMasks.push_back(normalizedFrameMask(image));
		}
		targetIndices->second.push_back(index);
	}
	if(activeHashes.empty())
		return result;

	const std::vector<QImage> * selectedSourceFrames = nullptr;
	size_t selectedSourceGroup = 0;
	double selectedGroupCost = std::numeric_limits<double>::infinity();
	bool selectedHorizontalFlip = false;
	double selectedDirectionConfidence = 0.0;

	for(const auto & [sourceGroup, groupPenalty] : adventureSourceGroups)
	{
		const auto groupFrames = sourceFrames.find(sourceGroup);
		if(groupFrames == sourceFrames.end() || groupFrames->second.empty())
			continue;

		double normalCost = 0.0;
		double flippedCost = 0.0;
		for(const QByteArray & hash : activeHashes)
		{
			const size_t targetIndex = targetIndicesByHash.at(hash).front();
			const auto & [targetGroup, targetFrame] = targetOrder[targetIndex];
			const QImage & targetImage = targetFrames.at(targetGroup).at(targetFrame);
			double bestNormal = std::numeric_limits<double>::infinity();
			double bestFlipped = std::numeric_limits<double>::infinity();
			for(const QImage & sourceImage : groupFrames->second)
			{
				bestNormal = std::min(bestNormal, positionedFrameColorDistance(targetImage, sourceImage, false));
				bestFlipped = std::min(bestFlipped, positionedFrameColorDistance(targetImage, sourceImage, true));
			}
			normalCost += bestNormal;
			flippedCost += bestFlipped;
		}
		normalCost /= activeHashes.size();
		flippedCost /= activeHashes.size();
		const bool autoHorizontalFlip = flippedCost + 0.01 < normalCost;
		const double directionConfidence =
			std::abs(normalCost - flippedCost)
			/ std::max(0.001, std::min(normalCost, flippedCost));
		const double orientationCost =
			std::min(normalCost, flippedCost);
		if(orientationCost + groupPenalty >= selectedGroupCost)
			continue;

		selectedSourceFrames = &groupFrames->second;
		selectedSourceGroup = sourceGroup;
		selectedGroupCost = orientationCost + groupPenalty;
		selectedHorizontalFlip =
			horizontalFlipOverride.value_or(
				autoHorizontalFlip && directionConfidence >= minimumDirectionConfidence
			);
		selectedDirectionConfidence =
			horizontalFlipOverride ? 1.0 : directionConfidence;
	}
	if(!selectedSourceFrames)
		return result;
	result.horizontalFlip = selectedHorizontalFlip;
	result.directionConfidence = selectedDirectionConfidence;

	std::vector<NormalizedFrameMask> selectedSourceMasks;
	selectedSourceMasks.reserve(selectedSourceFrames->size());
	for(const QImage & frame : *selectedSourceFrames)
	{
		const NormalizedFrameMask mask = normalizedFrameMask(frame);
		selectedSourceMasks.push_back(
			result.horizontalFlip ? flippedNormalizedMask(mask) : mask
		);
	}
	std::vector<std::vector<double>> matchCosts(
		activeHashes.size(),
		std::vector<double>(selectedSourceFrames->size(), std::numeric_limits<double>::infinity())
	);
	for(size_t target = 0; target < activeHashes.size(); ++target)
	{
		const size_t targetIndex = targetIndicesByHash.at(activeHashes[target]).front();
		const auto & [targetGroup, targetFrame] = targetOrder[targetIndex];
		const QImage & targetImage = targetFrames.at(targetGroup).at(targetFrame);
		for(size_t source = 0; source < selectedSourceFrames->size(); ++source)
		{
			matchCosts[target][source] =
				normalizedMaskDistance(targetMasks[target], selectedSourceMasks[source])
				+ 0.5 * positionedFrameColorDistance(
					targetImage,
					(*selectedSourceFrames)[source],
					result.horizontalFlip
				);
		}
	}

	const std::vector<size_t> aligned = HighResAnimationFrameMapping::alignCyclicFrames(
		activeHashes.size(),
		selectedSourceFrames->size(),
		[&matchCosts](size_t target, size_t source)
		{
			return matchCosts[target][source];
		}
	);

	if(aligned.size() != activeHashes.size())
		return result;

	for(size_t index = 0; index < activeHashes.size(); ++index)
	{
		if(aligned[index] < selectedSourceFrames->size())
		{
			for(const size_t targetIndex : targetIndicesByHash.at(activeHashes[index]))
				result.frames[targetIndex] = std::pair{selectedSourceGroup, aligned[index]};
		}
	}
	return result;
}

std::optional<int> creatureFactionForFrame(size_t group, size_t frame)
{
	if(
		!LIBRARY
		|| group != 0
		|| frame < 2
		|| frame - 2 >= LIBRARY->creh->size()
	)
		return std::nullopt;

	const Creature * creature = LIBRARY->creatures()->getByIndex(static_cast<int>(frame - 2));
	if(!creature)
		return std::nullopt;
	return creature->getFactionID().getNum();
}

std::map<int, QImage> buildCreatureFactionBackgrounds(
	const std::map<size_t, std::vector<QImage>> & sourceFrames,
	const std::map<size_t, std::vector<QImage>> & targetFrames,
	const std::vector<std::pair<size_t, size_t>> & frameOrder
)
{
	std::map<int, std::vector<FactionBackgroundFrame>> framesByFaction;
	for(const auto & [group, frame] : frameOrder)
	{
		const std::optional<int> faction = creatureFactionForFrame(group, frame);
		if(!faction)
			continue;
		const auto groupFrames = sourceFrames.find(group);
		const auto targetGroupFrames = targetFrames.find(group);
		if(
			groupFrames == sourceFrames.end()
			|| targetGroupFrames == targetFrames.end()
			|| frame >= groupFrames->second.size()
			|| frame >= targetGroupFrames->second.size()
		)
			continue;
		framesByFaction[*faction].push_back({
			&groupFrames->second[frame],
			&targetGroupFrames->second[frame],
		});
	}

	std::map<int, QImage> result;
	for(const auto & [faction, frames] : framesByFaction)
	{
		const QImage background = buildModalBackground(frames);
		if(!background.isNull())
			result.emplace(faction, background);
	}
	return result;
}

AdventureFrameTransform makeAdventureFrameTransform(
	const QImage & sourceImage,
	const QImage & guideImage
)
{
	constexpr int outputScale = 2;
	const QImage source = sourceImage.convertToFormat(QImage::Format_RGBA8888);
	const QImage guide = guideImage.convertToFormat(QImage::Format_RGBA8888);
	const QRect sourceBounds = alphaBoundingRect(source);
	const QRect guideBounds = alphaBoundingRect(guide);
	if(sourceBounds.isEmpty() || guideBounds.isEmpty())
		return {};

	const QRect sourceBody = alphaComponentBounds(source);
	const QRect guideBody = alphaComponentBounds(guide);
	if(sourceBody.isEmpty() || guideBody.isEmpty())
		return {};

	const double effectiveScale = std::min(
		static_cast<double>(guideBody.width() * outputScale) / sourceBody.width(),
		static_cast<double>(guideBody.height() * outputScale) / sourceBody.height()
	);
	const QPoint bodyCenter(
		qRound((guideBody.x() + guideBody.width() / 2.0) * static_cast<double>(outputScale)),
		qRound((guideBody.y() + guideBody.height()) * static_cast<double>(outputScale))
	);

	AdventureFrameTransform result;
	result.canvasSize = QSize(guide.width() * outputScale, guide.height() * outputScale);
	result.scale = effectiveScale;
	result.offsetX = bodyCenter.x()
		- (sourceBody.x() + sourceBody.width() / 2.0) * effectiveScale;
	result.offsetY = bodyCenter.y()
		- (sourceBody.y() + sourceBody.height()) * effectiveScale;
	return result;
}

QImage composeAdventureFrame(
	const QImage & sourceImage,
	const AdventureFrameTransform & transform
)
{
	// Keep the battle animation detail while restoring the map animation anchors.
	const QImage source = sourceImage.convertToFormat(QImage::Format_RGBA8888);
	const QRect sourceBounds = alphaBoundingRect(source);
	if(
		sourceBounds.isEmpty()
		|| transform.scale <= 0.0
		|| transform.canvasSize.isEmpty()
	)
		return {};

	QImage result(transform.canvasSize, QImage::Format_RGBA8888);
	if(result.isNull())
		return {};
	result.fill(Qt::transparent);

	const QSize resizedSize(
		std::max(1, qRound(sourceBounds.width() * transform.scale)),
		std::max(1, qRound(sourceBounds.height() * transform.scale))
	);
	const QImage resized = source.copy(sourceBounds).scaled(
		resizedSize,
		Qt::KeepAspectRatio,
		Qt::SmoothTransformation
	);
	if(resized.isNull())
		return {};

	const QPoint placement(
		qRound(transform.offsetX + sourceBounds.x() * transform.scale),
		qRound(transform.offsetY + sourceBounds.y() * transform.scale)
	);
	QPainter painter(&result);
	painter.setCompositionMode(QPainter::CompositionMode_Source);
	painter.drawImage(placement, resized);
	return result;
}

QImage scaleAlphaMask(const QImage & mask, const QSize & size)
{
	const QImage input = mask.convertToFormat(QImage::Format_ARGB32);
	if(input.isNull() || input.width() <= 0 || input.height() <= 0)
		return {};

	const int factorX = size.width() / input.width();
	const int factorY = size.height() / input.height();
	if(size.width() == input.width() * factorX
		&& size.height() == input.height() * factorY
		&& factorX == factorY
		&& factorX >= 2
		&& factorX <= xbrz::SCALE_FACTOR_MAX)
	{
		QImage result(size, QImage::Format_ARGB32);
		if(result.isNull())
			return {};
		xbrz::scale(
			static_cast<size_t>(factorX),
			reinterpret_cast<const uint32_t *>(input.constBits()),
			reinterpret_cast<uint32_t *>(result.bits()),
			input.width(),
			input.height(),
			xbrz::ColorFormat::ARGB
		);
		return result;
	}

	return input.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}
}
