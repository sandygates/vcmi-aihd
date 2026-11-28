/*
 * HighResDirectTypes.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "../HighResGenerationTypes.h"
#include "../../composition/ForegroundComposer.h"

#include <QByteArray>
#include <QImage>
#include <QSize>

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace HighResDirect
{
using ForegroundFrameKey = std::pair<size_t, size_t>;

enum class AnimationPreparationResult
{
	READY,
	FAILED_INPUT,
	FATAL_ERROR
};

enum class FrameCompositionMode
{
	SOURCE_OR_TARGET,
	ADVENTURE,
	SPELL_INT_SOURCE,
	SPELL_INT_BACKGROUND,
	FOREGROUND,
	FLAG_PORT,
	GUIDE_BOUNDARY,
	OPAQUE_BACKGROUND
};

struct AdventureTransform
{
	QSize canvasSize;
	double scale = 0.0;
	double offsetX = 0.0;
	double offsetY = 0.0;
};

struct ForegroundFrames
{
	std::map<std::string, std::map<ForegroundFrameKey, QImage>> preUpscaled;
	std::map<std::string, std::map<ForegroundFrameKey, size_t>> indices;
	std::map<std::string, std::map<size_t, ForegroundFrameKey>> keys;
	std::map<std::string, std::map<ForegroundFrameKey, QByteArray>> hashes;
};

struct AnimationData
{
	ResourcePath upscaleSource;
	QByteArray sourceData;
	QByteArray targetData;
	std::map<size_t, std::vector<QImage>> sourceFrames;
	std::map<size_t, std::vector<QImage>> targetFrames;
	std::vector<std::pair<size_t, size_t>> sourceOrder;
	std::vector<std::pair<size_t, size_t>> targetOrder;
	std::vector<std::optional<std::pair<size_t, size_t>>> sourceMapping;
	std::map<int, QImage> factionBackgrounds;
	std::map<ForegroundFrameKey, QImage> preUpscaledSpellIntSourceFrames;
	std::map<size_t, AdventureTransform> adventureFrameTransforms;
	std::map<size_t, std::vector<QImage>> flagPortFlagRemovalMasks;
	std::vector<bool> flagPortFrameUsesMapSource;
	QImage spellIntSourceBackground;
	QImage spellIntTargetBackground;
	const HighResForegroundComposer::Rule * foregroundRule = nullptr;
	QString sourceDecodeError;
	qint64 sourceReadNs = 0;
	qint64 sourceDecodeNs = 0;
	bool mapped = false;
	bool sourceDecoded = false;
	bool targetDecoded = false;
	bool spellIntFromScroll = false;
	bool keyOpaqueBackground = false;
	bool keyGuideBoundary = false;
	bool adventureFromBattle = false;
	bool adventureHorizontalFlip = false;
	bool adventureDirectionIsManual = false;
	double adventureDirectionConfidence = 0.0;
};

inline bool hasMappedSourceFrame(const AnimationData & animation, size_t frameIndex)
{
	return frameIndex < animation.sourceMapping.size()
		&& animation.sourceMapping[frameIndex].has_value();
}

inline FrameCompositionMode frameCompositionMode(const AnimationData & animation, size_t frameIndex)
{
	const bool hasSourceFrame = hasMappedSourceFrame(animation, frameIndex);
	const bool flagPortMapSource =
		frameIndex < animation.flagPortFrameUsesMapSource.size()
		&& animation.flagPortFrameUsesMapSource[frameIndex];

	if(animation.adventureFromBattle && hasSourceFrame)
		return FrameCompositionMode::ADVENTURE;
	if(animation.spellIntFromScroll && hasSourceFrame)
		return FrameCompositionMode::SPELL_INT_SOURCE;
	if(animation.spellIntFromScroll)
		return FrameCompositionMode::SPELL_INT_BACKGROUND;
	if(animation.foregroundRule && hasSourceFrame)
		return FrameCompositionMode::FOREGROUND;
	if(flagPortMapSource && hasSourceFrame)
		return FrameCompositionMode::FLAG_PORT;
	if(animation.keyGuideBoundary && hasSourceFrame)
		return FrameCompositionMode::GUIDE_BOUNDARY;
	if(animation.keyOpaqueBackground && hasSourceFrame)
		return FrameCompositionMode::OPAQUE_BACKGROUND;
	return FrameCompositionMode::SOURCE_OR_TARGET;
}

struct FrameComposition
{
	QImage image;
	QImage outputMask;
	bool preUpscaledForeground = false;
	bool preUpscaledSpellInt = false;
};
}
