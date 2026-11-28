/*
 * HighResDirectTaskTypes.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "../HighResGenerationState.h"

#include <QImage>
#include <QString>

#include <array>
#include <list>
#include <memory>
#include <mutex>
#include <string>

namespace HighResDirectTask
{
using HighResGenerationState::FinalizeScaleResult;
using HighResGenerationState::PreparedImage;
using HighResGenerationState::Workload;

struct DirectProcessResult
{
	PreparedImage prepared;
	std::array<FinalizeScaleResult, 3> scaleResults;
	int scaleCount = 0;
	Workload actualWorkload;
	QString error;
	std::string animationName;
	bool animationFrame = false;
	bool success = false;
	bool canceled = false;
};

struct DirectCompletedTask
{
	quint64 sequence = 0;
	Workload plannedWorkload;
	DirectProcessResult result;
};

struct DirectTask
{
	quint64 sequence = 0;
	QImage image;
	PreparedImage prepared;
	Workload plannedWorkload;
	qint64 sourceReadNs = 0;
	qint64 sourceDecodeNs = 0;
	bool preUpscaled = false;
	std::shared_ptr<void> memoryReservation;
};

struct DirectPreparedStage
{
	quint64 sequence = 0;
	Workload plannedWorkload;
	PreparedImage metadata;
	QImage image;
	QImage mask;
	QString error;
	std::shared_ptr<void> memoryReservation;
	bool preUpscaled = false;
	bool success = false;
	bool canceled = false;
};

struct DirectUpscaledStage
{
	DirectPreparedStage prepared;
	QImage image;
	QString error;
	std::shared_ptr<void> memoryReservation;
	bool success = false;
	bool canceled = false;
};

struct DirectPostprocessGroup
{
	quint64 sequence = 0;
	Workload plannedWorkload;
	PreparedImage prepared;
	std::array<FinalizeScaleResult, 3> scaleResults;
	int remainingScales = 0;
	bool failed = false;
	QString error;
	std::shared_ptr<void> memoryReservation;
	std::mutex mutex;
};

struct DirectX4Flight
{
	QImage image;
	QString error;
	bool done = false;
	bool canceled = false;
};

struct DirectX4CacheEntry
{
	QImage image;
	std::list<QString>::iterator lruPosition;
};

struct DirectPostprocessBase
{
	std::shared_ptr<DirectPostprocessGroup> group;
	std::shared_ptr<const QImage> image;
	std::shared_ptr<const QImage> mask;
	QString error;
	bool success = false;
	bool canceled = false;
};

struct DirectScaleTask
{
	std::shared_ptr<DirectPostprocessGroup> group;
	std::shared_ptr<const QImage> image;
	std::shared_ptr<const QImage> mask;
	int scale = 0;
};
}
