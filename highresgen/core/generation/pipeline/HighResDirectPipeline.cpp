/*
 * HighResDirectPipeline.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "../HighResModGenerator.h"
#include "../internal/HighResGenerationInternal.h"
#include "HighResDirectRuntime.h"
#include "../../composition/FlagPortComposer.h"
#include "../../composition/FlagPortMaskBuilder.h"
#include "../../composition/ForegroundComposer.h"
#include "../../composition/H3Palette.h"
#include "../../composition/HeroInfoSkillIcons.h"
#include "../../composition/InterfaceKeying.h"
#include "../../composition/SpellIntComposer.h"
#include "../../composition/UnSpecialtyComposer.h"
#include "../../composition/CutoutBoundaryConfig.h"
#include "../../imaging/HighResMask.h"
#include "../../imaging/ImageDenoiser.h"
#include "../../imaging/ImageQuantizer.h"
#include "../../resources/AdventureDirectionOverrides.h"
#include "../../resources/AnimationFrameMapping.h"
#include "../../../../client/filters/xBRZ/xbrz.h"

#include "../../../../lib/VCMIDirs.h"

#pragma push_macro("emit")
#undef emit
#include "../../../../lib/CCreatureHandler.h"
#include "../../../../lib/GameLibrary.h"
#pragma pop_macro("emit")

#include "../../../../lib/ScopeGuard.h"
#include "../../../../lib/constants/EntityIdentifiers.h"
#include "../../../../lib/filesystem/Filesystem.h"
#include "../../../../lib/json/JsonNode.h"
#include "../../../../lib/logging/CLogger.h"
#include "../../../../lib/mapping/MapFeaturesH3M.h"
#include "../../../../lib/mapping/MapFormat.h"
#include "../../../../lib/modding/ModScope.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QImageWriter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QPainter>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUuid>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <future>
#include <limits>
#include <numeric>
#include <queue>
#include <thread>

#if defined(_WIN32)
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	include <windows.h>
#elif defined(__linux__)
#	include <sys/sysinfo.h>
#elif defined(__APPLE__)
#	include <sys/sysctl.h>
#endif

#include <QThread>

using namespace HighResGenerationInternal;

using namespace HighResDirectRuntime;


void HighResModGenerator::startDirectGeneration()
{
#if defined(VCMI_INPROCESS_REALESRGAN)
	const QString modelDirectory = QDir(QFileInfo(currentOptions.backendPath).absolutePath())
		.filePath(QStringLiteral("models"));
	QElapsedTimer loadTimer;
	loadTimer.start();
	beginLoggedOperation(QStringLiteral("backend-init"));
	QString error;
	if(!ensureInferencePool(realEsrganInstanceCount, modelDirectory, error))
	{
		endLoggedOperation(QStringLiteral("backend-init"), loadTimer.nsecsElapsed() / 1000000, QStringLiteral("failed"));
		if(cancelRequested.load())
			finishCanceled();
		else
			finishWithError(error);
		return;
	}
	endLoggedOperation(QStringLiteral("backend-init"), loadTimer.nsecsElapsed() / 1000000, QStringLiteral("complete"));
	if(cancelRequested.load())
	{
		finishCanceled();
		return;
	}

	hardwareProfile.gpuName = realEsrganPool.front()->deviceName();
	activeGenerationPhase = QStringLiteral("generate");
	beginLoggedOperation(activeGenerationPhase);
	preparePhaseTimer.restart();
	const qint64 totalWorkloadUs = plannedTotalWorkload.totalUs();
	const auto workloadShare = [totalWorkloadUs](qint64 workloadUs)
	{
		return totalWorkloadUs > 0
			? 100.0 * static_cast<double>(workloadUs) / totalWorkloadUs
			: 0.0;
	};
	appendGenerationTextLog(QStringLiteral("  WORKLOAD cpu_us=%1 gpu_us=%2 io_us=%3 cpu_share=%4 gpu_share=%5 io_share=%6 "
										   "resources=%7 workers=%8 instances=%9 pipeline=prepare,upscale,postprocess")
								.arg(plannedTotalWorkload.cpuUs)
								.arg(plannedTotalWorkload.gpuUs)
								.arg(plannedTotalWorkload.ioUs)
								.arg(QString::number(workloadShare(plannedTotalWorkload.cpuUs), 'f', 3))
								.arg(QString::number(workloadShare(plannedTotalWorkload.gpuUs), 'f', 3))
								.arg(QString::number(workloadShare(plannedTotalWorkload.ioUs), 'f', 3))
								.arg(resourceWorkloads.size())
								.arg(generationThreadCount)
								.arg(realEsrganInstanceCount));
	emitProgress(1, tr("Real-ESRGAN is ready. Generating selected resources..."), 1.0);
	runDirectGeneration();
#else
	finishWithError(tr("The in-process Real-ESRGAN backend is not available on this platform."));
#endif
}


void HighResModGenerator::commitDirectProcessResult(
	const Workload & plannedWorkload,
	DirectProcessResult result
)
{
	const QString itemName = result.prepared.type == PreparedImage::EType::ANIMATION_FRAME
		? QString::fromStdString(result.prepared.animation.getName())
		: QString::fromStdString(result.prepared.resource.getName());
	for(int index = 0; index < result.scaleCount; ++index)
	{
		const FinalizeScaleResult & scaleResult = result.scaleResults[index];
		if(scaleResult.ignored)
		{
			logGlobal->warn(
				"HD mod generation: skipping resource outside DATA or SPRITES: %s",
				itemName.toStdString()
			);
			continue;
		}
		if(scaleResult.scale == 4)
			logX4Result(result.prepared, &scaleResult);
		else if(scaleResult.skipped)
			logReusedOutput(result.prepared, scaleResult.scale, scaleResult.relativePath);
		else
			logScaleResult(result.prepared, scaleResult);
		if(scaleResult.skipped)
			++skippedOutputCount;
		emit resourceGenerated(
			QString::fromStdString(
				result.prepared.type == PreparedImage::EType::STATIC_IMAGE
					? result.prepared.resource.getName()
					: result.prepared.animation.getName()
			),
			result.prepared.type == PreparedImage::EType::STATIC_IMAGE
				? static_cast<int>(result.prepared.resource.getType())
				: static_cast<int>(EResType::ANIMATION),
			scaleResult.scale
		);
	}

	recordActualWorkload(plannedWorkload, result.actualWorkload);
	preparedImages.push_back(std::move(result.prepared));
}

int HighResModGenerator::directPipelineCapacity() const
{
	return std::clamp(std::max(1, generationThreadCount) * 4, 8, 16);
}
