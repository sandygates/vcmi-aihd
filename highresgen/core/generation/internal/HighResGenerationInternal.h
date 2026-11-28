/*
 * HighResGenerationInternal.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include "../HighResGenerationTypes.h"
#include "../animation/HighResDefAnimationDecoder.h"
#include "../legacy/HighResPcxDecoder.h"
#include "../../composition/ForegroundComposer.h"
#include "../../../../lib/filesystem/ResourcePath.h"

#include <QByteArray>
#include <QImage>
#include <QRect>
#include <QSize>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class QFileInfo;
class QDir;
class JsonNode;

namespace HighResGenerationInternal
{
inline constexpr int generationFormatVersion = 113;
inline constexpr const char * generatedMetadataFileName = "hd-generation.json";
inline constexpr double minimumDirectionConfidence = 0.10;
inline constexpr int startupCalibrationSamples = 10;

class ScopedAtomicFlag
{
public:
	explicit ScopedAtomicFlag(std::atomic_bool & flag) : flag(flag)
	{
		flag = true;
	}

	~ScopedAtomicFlag()
	{
		flag = false;
	}

	ScopedAtomicFlag(const ScopedAtomicFlag &) = delete;
	ScopedAtomicFlag & operator=(const ScopedAtomicFlag &) = delete;

private:
	std::atomic_bool & flag;
};

struct AdventureFrameMappingConfig
{
	ResourcePath source;
	bool horizontalFlip = false;
	std::map<size_t, std::optional<std::pair<size_t, size_t>>> frames;
};

struct UnSpecialtyFrameSource
{
	ResourcePath animation;
	std::pair<size_t, size_t> frame;
};

struct UnSpecialtyFrameMappingConfig
{
	ResourcePath background;
	std::pair<size_t, size_t> backgroundFrame;
	std::map<size_t, UnSpecialtyFrameSource> frames;
};

struct AdventureFrameMapping
{
	std::vector<std::optional<std::pair<size_t, size_t>>> frames;
	bool horizontalFlip = false;
	double directionConfidence = 0.0;
};

struct AdventureFrameTransform
{
	QSize canvasSize;
	double scale = 0.0;
	double offsetX = 0.0;
	double offsetY = 0.0;
};

QString csvField(QString value);
QStringList parseCsvLine(const QString & line);
QString algorithmKey(HighResGeneration::EAlgorithm algorithm);
QString sizeBucket(qint64 pixels);
std::optional<int> indexedEntity(const JsonNode & node);
QString scaleListLabel(const std::vector<int> & scales);
QString finalizeOperationName(const std::vector<int> & scales);
QString timingKey(
	HighResGeneration::EAlgorithm algorithm,
	int scale,
	HighResGeneration::EResourceCategory category,
	qint64 pixels
);
qint64 generatedModGenerationStart(const QDir & modRoot);
bool generatedFileIsComplete(const QFileInfo & file, qint64 generationStart);
bool generatedModIsCurrent(const QDir & modRoot);
int readGeneratedModFaceRestoration(const QDir & modRoot);
bool resourceNameLess(const std::string & lhs, const std::string & rhs);
QRect alphaBoundingRect(const QImage & image);
double speedFromTimeScale(double timeScale);
QString estimationModelPath(const QString & algorithm);
int pipelineWorkerCount(bool multithreaded);
qint64 pipelineWallTimeUs(const HighResGeneration::Workload & workload, int workerCount);
qint64 medianDuration(std::vector<qint64> values);
bool imagesMatchWithinTolerance(const QImage & lhs, const QImage & rhs);
const std::vector<HighResForegroundComposer::Rule> & configuredForegroundRules();
const HighResForegroundComposer::Rule * configuredForegroundRule(const std::string & resource);
QByteArray frameContentHash(const QImage & image);
bool buildAnimationMappingReviewData(
	HighResGeneration::AnimationMappingReview & review,
	QString & error,
	const std::function<void(int, int)> & progress
);

const std::map<int, ResourcePath> & flagPortSourceAnimations();
const AdventureFrameMappingConfig * adventureFrameMapping(const ResourcePath & resource);
std::optional<ResourcePath> adventureAnimationSource(const ResourcePath & resource);
std::optional<bool> adventureHorizontalFlipOverride(const ResourcePath & resource);
const UnSpecialtyFrameMappingConfig & unSpecialtyFrameMappings();
const UnSpecialtyFrameSource * unSpecialtyFrameMapping(size_t frame);

AdventureFrameMapping mapAdventureFrames(
	const std::map<size_t, std::vector<QImage>> & targetFrames,
	const std::vector<std::pair<size_t, size_t>> & targetOrder,
	const std::map<size_t, std::vector<QImage>> & sourceFrames,
	std::optional<bool> horizontalFlipOverride
);

std::optional<int> creatureFactionForFrame(size_t group, size_t frame);
std::map<int, QImage> buildCreatureFactionBackgrounds(
	const std::map<size_t, std::vector<QImage>> & sourceFrames,
	const std::map<size_t, std::vector<QImage>> & targetFrames,
	const std::vector<std::pair<size_t, size_t>> & frameOrder
);

AdventureFrameTransform makeAdventureFrameTransform(
	const QImage & sourceImage,
	const QImage & guideImage
);
QImage composeAdventureFrame(
	const QImage & sourceImage,
	const AdventureFrameTransform & transform
);
QImage scaleAlphaMask(const QImage & mask, const QSize & size);

}
