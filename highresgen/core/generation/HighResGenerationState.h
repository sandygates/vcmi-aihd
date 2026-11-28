/*
 * HighResGenerationState.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "../../../lib/filesystem/ResourcePath.h"
#include "HighResGenerationTypes.h"

#include <QImage>
#include <QPoint>
#include <QRect>
#include <QSize>
#include <QString>

#include <array>
#include <map>
#include <vector>

namespace HighResGenerationState
{
using EResourceCategory = HighResGeneration::EResourceCategory;
using Workload = HighResGeneration::Workload;

struct PreparedImage
{
	enum class EType
	{
		STATIC_IMAGE,
		ANIMATION_FRAME
	};

	EType type = EType::STATIC_IMAGE;
	ResourcePath resource;
	AnimationPath animation;
	size_t group = 0;
	size_t frame = 0;
	QString inputPath;
	QString maskPath;
	QString contentHash;
	QSize sourceSize;
	QSize outputSize;
	QRect preparationCrop;
	QImage outputMask;
	bool hasMask = false;
	EResourceCategory category = EResourceCategory::UNKNOWN;
	int quantizationBits = 8;
	qint64 sourceBytes = 0;
	qint64 pixelCount = 0;
	qint64 prepareNs = 0;
	qint64 sourceReadNs = 0;
	qint64 sourceDecodeNs = 0;
	qint64 prepareCpuNs = 0;
	qint64 inputWriteNs = 0;
	qint64 backendX4Ns = -1;
	qint64 backendReadNs = 0;
	std::array<qint64, 3> finalizeNs = {};
	std::array<qint64, 3> scaleMaskNs = {};
	std::array<qint64, 3> encodeNs = {};
	std::array<qint64, 3> commitNs = {};
};

struct InterfaceKeyingPlacement
{
	QPoint position;
	bool centered = false;
};

struct PreparedAnimation
{
	AnimationPath resource;
	std::map<size_t, std::vector<QString>> frames;
	qint64 sourceBytes = 0;
	qint64 sourceReadNs = 0;
	qint64 sourceDecodeNs = 0;
};

struct TimingStats
{
	qint64 items = 0;
	qint64 pixels = 0;
	qint64 prepareMs = 0;
	qint64 sourceReadMs = 0;
	qint64 sourceDecodeMs = 0;
	qint64 prepareCpuMs = 0;
	qint64 inputWriteMs = 0;
	qint64 backendMs = 0;
	qint64 backendReadMs = 0;
	qint64 finalizeMs = 0;
	qint64 resizeMs = 0;
	qint64 maskMs = 0;
	qint64 encodeMs = 0;
	qint64 commitMs = 0;
};

struct HardwareProfile
{
	int cpuThreads = 0;
	qint64 memoryTotalBytes = 0;
	qint64 memoryAvailableBytes = 0;
	qint64 diskFreeBytes = 0;
	QString gpuName;
};

struct FinalizeScaleResult
{
	int scale = 0;
	QString relativePath;
	qint64 durationNs = 0;
	qint64 backendReadNs = 0;
	qint64 scaleMaskNs = 0;
	qint64 encodeNs = 0;
	qint64 commitNs = 0;
	bool skipped = false;
	bool ignored = false;
	bool failed = false;
	QString error;
};

struct FinalizeResult
{
	std::array<FinalizeScaleResult, 3> scaleResults;
	int scaleCount = 0;
	qint64 backendReadNs = 0;
	qint64 denoiseNs = 0;
	QString error;
};

struct AnimationLayoutResult
{
	int scale = 0;
	QString relativePath;
	qint64 encodeNs = 0;
	qint64 commitNs = 0;
	bool skipped = false;
	bool ignored = false;
	QString error;
};
}
