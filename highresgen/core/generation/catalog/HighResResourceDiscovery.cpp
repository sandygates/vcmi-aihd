/*
 * HighResResourceDiscovery.cpp, part of VCMI engine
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

#include "../../composition/FlagPortComposer.h"
#include "../../composition/ForegroundComposer.h"
#include "../../imaging/ImageDenoiser.h"

#include "../../../../lib/constants/EntityIdentifiers.h"
#include "../../../../lib/filesystem/CArchiveLoader.h"
#include "../../../../lib/filesystem/CZipLoader.h"
#include "../../../../lib/filesystem/Filesystem.h"
#include "../../../../lib/logging/CLogger.h"
#include "../../../../lib/modding/ModScope.h"

#include <QDirIterator>
#include <QFile>
#include <QImageReader>
#include <QMutex>
#include <QMutexLocker>

#include <algorithm>
#include <cstring>
#include <set>

using namespace HighResGenerationInternal;

namespace
{
bool imagesPixelEqual(const QImage & lhs, const QImage & rhs)
{
	if(lhs.size() != rhs.size())
		return false;

	const QImage a = lhs.format() == QImage::Format_RGBA8888
		? lhs
		: lhs.convertToFormat(QImage::Format_RGBA8888);
	const QImage b = rhs.format() == QImage::Format_RGBA8888
		? rhs
		: rhs.convertToFormat(QImage::Format_RGBA8888);
	const int width = a.width();
	const int height = a.height();
	const size_t rowBytes = static_cast<size_t>(width) * 4;
	for(int y = 0; y < height; ++y)
	{
		const uchar * rowA = a.constScanLine(y);
		const uchar * rowB = b.constScanLine(y);
		if(std::memcmp(rowA, rowB, rowBytes) == 0)
			continue;
		for(int x = 0; x < width; ++x)
		{
			const uchar alphaA = rowA[x * 4 + 3];
			const uchar alphaB = rowB[x * 4 + 3];
			if(alphaA == 0 && alphaB == 0)
				continue;
			if(
				alphaA != alphaB
				|| rowA[x * 4] != rowB[x * 4]
				|| rowA[x * 4 + 1] != rowB[x * 4 + 1]
				|| rowA[x * 4 + 2] != rowB[x * 4 + 2]
			)
			{
				return false;
			}
		}
	}
	return true;
}
}

HighResModGenerator::EDuplicateDiffLevel HighResModGenerator::compareResourceCopyBytes(
	const ResourcePath & resource,
	const QByteArray & candidateData,
	const QByteArray & effectiveData
)
{
	if(candidateData.isEmpty() || effectiveData.isEmpty())
		return EDuplicateDiffLevel::UNKNOWN;

	if(
		candidateData.size() == effectiveData.size()
		&& std::memcmp(
			candidateData.constData(),
			effectiveData.constData(),
			static_cast<size_t>(candidateData.size())
		) == 0
	)
	{
		return EDuplicateDiffLevel::IDENTICAL;
	}

	try
	{
		std::map<size_t, std::vector<QImage>> candFrames;
		std::map<size_t, std::vector<QImage>> effFrames;
		ResourceInfo candInfo;
		ResourceInfo effInfo;
		const bool candDecoded = decodeResourceFramesData(
			candidateData,
			resource,
			candidateData.size(),
			candFrames,
			candInfo
		);
		const bool effDecoded = decodeResourceFramesData(
			effectiveData,
			resource,
			effectiveData.size(),
			effFrames,
			effInfo
		);
		if(!candDecoded && !effDecoded)
			return EDuplicateDiffLevel::UNKNOWN;
		if(candDecoded != effDecoded)
			return EDuplicateDiffLevel::VISUAL_DIFF;
		if(candFrames.size() != effFrames.size())
			return EDuplicateDiffLevel::VISUAL_DIFF;

		auto candIt = candFrames.cbegin();
		auto effIt = effFrames.cbegin();
		for(; candIt != candFrames.cend(); ++candIt, ++effIt)
		{
			if(candIt->first != effIt->first)
				return EDuplicateDiffLevel::VISUAL_DIFF;
			const auto & candGroup = candIt->second;
			const auto & effGroup = effIt->second;
			if(candGroup.size() != effGroup.size())
				return EDuplicateDiffLevel::VISUAL_DIFF;
			for(size_t frameIdx = 0; frameIdx < candGroup.size(); ++frameIdx)
			{
				if(!imagesPixelEqual(candGroup[frameIdx], effGroup[frameIdx]))
					return EDuplicateDiffLevel::VISUAL_DIFF;
			}
		}
		return EDuplicateDiffLevel::PIXEL_EQUAL;
	}
	catch(const std::exception & exception)
	{
		logGlobal->warn(
			"HD mod generation: failed to compare duplicate copies for %s: %s",
			resource.getName(),
			exception.what()
		);
		return EDuplicateDiffLevel::UNKNOWN;
	}
}

HighResModGenerator::EDuplicateDiffLevel HighResModGenerator::compareResourceCopies(
	const ResourcePath & resource,
	const ISimpleResourceLoader * candidateLoader,
	const ISimpleResourceLoader * effectiveLoader
)
{
	if(candidateLoader == nullptr || effectiveLoader == nullptr)
		return EDuplicateDiffLevel::UNKNOWN;

	try
	{
		const auto candStream = candidateLoader->load(resource);
		const auto effStream = effectiveLoader->load(resource);
		if(!candStream || !effStream)
			return EDuplicateDiffLevel::UNKNOWN;

		const auto candRaw = candStream->readAll();
		const auto effRaw = effStream->readAll();
		if(
			candRaw.second <= 0
			|| effRaw.second <= 0
			|| candRaw.second > std::numeric_limits<int>::max()
			|| effRaw.second > std::numeric_limits<int>::max()
		)
		{
			return EDuplicateDiffLevel::UNKNOWN;
		}

		const QByteArray candData(
			reinterpret_cast<const char *>(candRaw.first.get()),
			static_cast<int>(candRaw.second)
		);
		const QByteArray effData(
			reinterpret_cast<const char *>(effRaw.first.get()),
			static_cast<int>(effRaw.second)
		);
		return compareResourceCopyBytes(resource, candData, effData);
	}
	catch(const std::exception & exception)
	{
		logGlobal->warn(
			"HD mod generation: failed to compare duplicate copies for %s: %s",
			resource.getName(),
			exception.what()
		);
		return EDuplicateDiffLevel::UNKNOWN;
	}
}

bool HighResModGenerator::isTerrainResource(const ResourcePath & resource)
{
	return categoryForResource(resource) == EResourceCategory::TERRAIN_TILES;
}

std::map<HighResModGenerator::EResourceCategory, int> HighResModGenerator::categoryCounts()
{
	std::map<EResourceCategory, int> result;
	for(const auto & [category, resources] : categorizedResources())
		result[category] = static_cast<int>(resources.size());
	return result;
}

std::map<HighResModGenerator::EResourceCategory, std::vector<ResourcePath>>
HighResModGenerator::categorizedResources(
	const std::function<void(int, int)> & progress,
	const ISimpleResourceLoader * explicitLoader
)
{
	std::map<EResourceCategory, std::vector<ResourcePath>> result;
	const ISimpleResourceLoader * builtinResources = explicitLoader != nullptr
		? explicitLoader
		: CResourceHandler::get(ModScope::scopeBuiltin());
	if(!builtinResources)
		return result;

	const auto resources = builtinResources->getFilteredFiles(
		[](const ResourcePath & resource)
		{
			if(resource.getType() == EResType::IMAGE)
				return !scaledResourcePath(resource, supportedScales.front()).isEmpty();
			return resource.getType() == EResType::ANIMATION;
		}
	);

	const int resourceCount = static_cast<int>(resources.size());
	int processedCount = 0;
	for(const ResourcePath & resource : resources)
	{
		result[categoryForResource(resource)].push_back(resource);
		++processedCount;
		if(progress && (processedCount % 128 == 0 || processedCount == resourceCount))
			progress(processedCount, resourceCount);
	}
	for(auto & [category, categoryResources] : result)
	{
		std::sort(
			categoryResources.begin(),
			categoryResources.end(),
			[](const ResourcePath & lhs, const ResourcePath & rhs)
			{
				return resourceNameLess(lhs.getOriginalName(), rhs.getOriginalName());
			}
		);
	}
	return result;
}

std::vector<ResourcePath> HighResModGenerator::resourcesForCategories(const std::set<EResourceCategory> & categories)
{
	std::vector<ResourcePath> result;
	const auto categorized = categorizedResources();
	for(const auto & [category, resources] : categorized)
	{
		if(categories.contains(category))
			result.insert(result.end(), resources.begin(), resources.end());
	}
	std::sort(
		result.begin(),
		result.end(),
		[](const ResourcePath & lhs, const ResourcePath & rhs)
		{
			return resourceNameLess(lhs.getOriginalName(), rhs.getOriginalName());
		}
	);
	return result;
}

std::vector<ResourcePath> HighResModGenerator::cutoutAffectedResources()
{
	std::vector<ResourcePath> result = resourcesForCategories({EResourceCategory::MAIN_MENU});
	const auto add = [&result](const std::string & name, EResType type)
	{
		const ResourcePath resource(name, type);
		const auto existing = std::find_if(
			result.begin(),
			result.end(),
			[&resource](const ResourcePath & candidate)
			{
				return candidate.getType() == resource.getType() && candidate.getName() == resource.getName();
			}
		);
		if(existing == result.end())
			result.push_back(resource);
	};

	for(const char * name : {
			"SPRITES/ILCK22",
			"SPRITES/ILCK30",
			"SPRITES/ILCK42",
			"SPRITES/ILCKB",
			"SPRITES/ILCKS",
			"SPRITES/IMRL30",
			"SPRITES/IMRL42",
			"SPRITES/IMRLB",
			"SPRITES/FLAGPORT",
			"SPRITES/CPRSMALL",
			"SPRITES/UN32",
			"SPRITES/UN44",
			"SPRITES/RESOURCE",
			"SPRITES/SMALRES",
			"SPRITES/SPELLINT",
		})
	{
		add(name, EResType::ANIMATION);
	}
	add("DATA/ADSTATHR", EResType::IMAGE);

	std::sort(
		result.begin(),
		result.end(),
		[](const ResourcePath & lhs, const ResourcePath & rhs)
		{
			return resourceNameLess(lhs.getOriginalName(), rhs.getOriginalName());
		}
	);
	return result;
}

std::vector<HighResModGenerator::ForegroundCutoutSource> HighResModGenerator::foregroundCutoutSources()
{
	std::vector<ForegroundCutoutSource> result;
	for(const HighResForegroundComposer::Rule & rule : configuredForegroundRules())
	{
		if(rule.transparent)
			continue;
		result.push_back({
			ResourcePath(rule.source, EResType::ANIMATION),
			rule.targets,
			rule.sourceUpscaleFactor,
		});
	}
	return result;
}

bool HighResModGenerator::inspectResource(
	const ResourcePath & resource,
	ResourceInfo & info,
	const ISimpleResourceLoader * explicitLoader
)
{
	const ISimpleResourceLoader * loader = explicitLoader != nullptr
		? explicitLoader
		: CResourceHandler::get(ModScope::scopeBuiltin());
	if(!loader)
		return false;

	static QMutex cacheMutex;
	static QHash<QString, ResourceInfo> cache;
	const QString cacheKey =
		QString::number(reinterpret_cast<quintptr>(loader), 16)
		+ QLatin1Char('|')
		+ QString::fromStdString(resource.getName())
		+ QLatin1Char('|')
		+ QString::number(static_cast<int>(resource.getType()));
	{
		QMutexLocker locker(&cacheMutex);
		const auto cached = cache.constFind(cacheKey);
		if(cached != cache.constEnd())
		{
			info = cached.value();
			return true;
		}
	}

	try
	{
		const auto resourceStream = loader->load(resource);
		if(!resourceStream)
			return false;
		auto rawData = resourceStream->readAll();
		if(rawData.second <= 0 || rawData.second > std::numeric_limits<int>::max())
			return false;

		const QByteArray data(reinterpret_cast<const char *>(rawData.first.get()), static_cast<int>(rawData.second));
		info = ResourceInfo();
		info.resource = resource;
		info.byteSize = rawData.second;
		info.animation = resource.getType() == EResType::ANIMATION;

		if(info.animation)
		{
			QString error;
			const bool result = inspectDefAnimation(data, info.dimensions, info.frameCount, error);
			if(result)
			{
				QMutexLocker locker(&cacheMutex);
				cache.insert(cacheKey, info);
			}
			return result;
		}

		if(isH3Pcx(data))
		{
			if(!hasBytes(data, 0, 12))
				return false;
			const auto * bytes = reinterpret_cast<const uchar *>(data.constData());
			info.dimensions = QSize(static_cast<int>(readUInt32LE(bytes + 4)), static_cast<int>(readUInt32LE(bytes + 8)));
			if(info.dimensions.isValid())
			{
				QMutexLocker locker(&cacheMutex);
				cache.insert(cacheKey, info);
				return true;
			}
			return false;
		}

		QBuffer buffer;
		buffer.setData(data);
		buffer.open(QIODevice::ReadOnly);
		QImageReader reader(&buffer);
		reader.setDecideFormatFromContent(true);
		info.dimensions = reader.size();
		if(info.dimensions.isValid())
		{
			QMutexLocker locker(&cacheMutex);
			cache.insert(cacheKey, info);
			return true;
		}
		return false;
	}
	catch(const std::exception & exception)
	{
		logGlobal->warn("HD mod generation: failed to inspect %s: %s", resource.getName(), exception.what());
		return false;
	}
}

bool HighResModGenerator::resourceFrameSize(
	const ResourcePath & resource,
	std::optional<size_t> groupIndex,
	std::optional<size_t> frameIndex,
	QSize & size
)
{
	size = {};
	if(resource.getType() == EResType::IMAGE)
	{
		ResourceInfo info;
		if(!inspectResource(resource, info))
			return false;
		size = info.dimensions;
		return size.isValid();
	}
	if(resource.getType() != EResType::ANIMATION)
		return false;

	try
	{
		const ISimpleResourceLoader * loader = CResourceHandler::get(ModScope::scopeBuiltin());
		if(!loader)
			return false;
		const QString cacheKey =
			QString::number(reinterpret_cast<quintptr>(loader), 16)
			+ QLatin1Char('|')
			+ QString::fromStdString(resource.getName());
		static QMutex frameSizeCacheMutex;
		static QHash<QString, std::map<size_t, std::vector<QSize>>> frameSizeCache;
		std::map<size_t, std::vector<QSize>> sizes;
		bool foundInCache = false;
		{
			QMutexLocker locker(&frameSizeCacheMutex);
			const auto cached = frameSizeCache.constFind(cacheKey);
			if(cached != frameSizeCache.constEnd())
			{
				sizes = cached.value();
				foundInCache = true;
			}
		}
		if(!foundInCache)
		{
			const auto resourceStream = loader->load(resource);
			if(!resourceStream)
				return false;
			const auto rawData = resourceStream->readAll();
			if(rawData.second <= 0 || rawData.second > std::numeric_limits<int>::max())
				return false;

			const QByteArray data(
				reinterpret_cast<const char *>(rawData.first.get()),
				static_cast<int>(rawData.second)
			);
			QString error;
			if(!inspectDefAnimationFrameSizes(data, sizes, error))
			{
				logGlobal->debug(
					"HD mod generation: failed to inspect frame sizes for %s: %s",
					resource.getName(),
					error.toStdString()
				);
				return false;
			}
			QMutexLocker locker(&frameSizeCacheMutex);
			frameSizeCache.insert(cacheKey, sizes);
		}

		const auto group = groupIndex
			? sizes.find(*groupIndex)
			: sizes.begin();
		if(group == sizes.end() || group->second.empty())
			return false;
		const size_t selectedFrame = frameIndex.value_or(0);
		if(selectedFrame >= group->second.size())
			return false;
		size = group->second.at(selectedFrame);
		return size.isValid();
	}
	catch(const std::exception & exception)
	{
		logGlobal->warn(
			"HD mod generation: failed to inspect frame size for %s: %s",
			resource.getName(),
			exception.what()
		);
		return false;
	}
}

bool HighResModGenerator::isExternalFrameAnimationStub(const ResourcePath & resource)
{
	if(resource.getType() != EResType::ANIMATION)
		return false;

	const ISimpleResourceLoader * loader = CResourceHandler::get(ModScope::scopeBuiltin());
	const QString cacheKey =
		QString::number(reinterpret_cast<quintptr>(loader), 16)
		+ QLatin1Char('|')
		+ QString::fromStdString(resource.getName());
	static QMutex cacheMutex;
	static QHash<QString, bool> cache;
	{
		QMutexLocker locker(&cacheMutex);
		const auto cached = cache.constFind(cacheKey);
		if(cached != cache.constEnd())
			return cached.value();
	}

	bool result = false;
	try
	{
		if(loader)
		{
			const auto resourceStream = loader->load(resource);
			if(resourceStream)
			{
				const auto rawData = resourceStream->readAll();
				if(rawData.second >= 16 + 256 * 3)
				{
					const QByteArray data(
						reinterpret_cast<const char *>(rawData.first.get()),
						static_cast<int>(rawData.second)
					);
					const auto * bytes = reinterpret_cast<const uchar *>(data.constData());
					const quint32 totalBlocks = readUInt32LE(bytes + 12);
					qint64 position = 16 + 256 * 3;
					for(quint32 block = 0; block < totalBlocks && !result; ++block)
					{
						if(!hasBytes(data, position, 16))
							break;
						const quint32 entries = readUInt32LE(bytes + position + 4);
						position += 16;
						if(!hasBytes(data, position, static_cast<qint64>(entries) * 13))
							break;
						for(quint32 frame = 0; frame < entries; ++frame)
						{
							const qint64 nameOffset = position + static_cast<qint64>(frame) * 13;
							QByteArray frameName = QByteArray::fromRawData(
								data.constData() + nameOffset,
								13
							);
							const int terminator = frameName.indexOf('\0');
							if(terminator >= 0)
								frameName.truncate(terminator);
							if(frameName.trimmed().toLower().endsWith(".wgd"))
							{
								result = true;
								break;
							}
						}
						position += static_cast<qint64>(entries) * 17;
					}
				}
			}
		}
	}
	catch(const std::exception & exception)
	{
		logGlobal->warn(
			"HD mod generation: failed to inspect animation frame names for %s: %s",
			resource.getName(),
			exception.what()
		);
	}

	if(result)
	{
		logGlobal->info(
			"HD mod generation: animation %s is excluded because it uses external frame identifiers",
			resource.getName()
		);
	}
	{
		QMutexLocker locker(&cacheMutex);
		cache.insert(cacheKey, result);
	}
	return result;
}

bool HighResModGenerator::loadResourcePreview(const ResourcePath & resource, QVector<QImage> & frames, ResourceInfo & info)
{
	frames.clear();
	try
	{
		const ISimpleResourceLoader * loader = CResourceHandler::get(ModScope::scopeBuiltin());
		if(!loader)
			return false;
		const auto resourceStream = loader->load(resource);
		if(!resourceStream)
			return false;
		auto rawData = resourceStream->readAll();
		if(rawData.second <= 0 || rawData.second > std::numeric_limits<int>::max())
			return false;

		const QByteArray data(reinterpret_cast<const char *>(rawData.first.get()), static_cast<int>(rawData.second));
		info = ResourceInfo();
		info.resource = resource;
		info.byteSize = rawData.second;
		info.animation = resource.getType() == EResType::ANIMATION;

		if(info.animation)
		{
			std::map<size_t, std::vector<QImage>> decodedFrames;
			QString error;
			if(!decodeDefAnimation(data, decodedFrames, error))
				return false;

			for(auto & [group, groupFrames] : decodedFrames)
			{
				for(QImage & frame : groupFrames)
				{
					if(!frames.empty() && frames.front().size() != frame.size())
						frame = frame.scaled(frames.front().size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
					frames.push_back(std::move(frame));
				}
			}
			info.frameCount = frames.size();
			info.dimensions = frames.isEmpty() ? QSize() : frames.front().size();
			return !frames.empty();
		}

		QImage image;
		if(!decodeImage(data, image))
			return false;
		info.dimensions = image.size();
		info.frameCount = 1;
		frames.push_back(std::move(image));
		return true;
	}
	catch(const std::exception & exception)
	{
		logGlobal->warn("HD mod generation: failed to load preview for %s: %s", resource.getName(), exception.what());
		return false;
	}
}

bool HighResModGenerator::loadResourcePreviewSnapshot(
	const ResourcePath & resource,
	QByteArray & sourceData,
	ResourceInfo & info,
	std::vector<ResourceFrameReference> & references,
	QImage & firstFrame,
	const ISimpleResourceLoader * explicitLoader
)
{
	sourceData.clear();
	references.clear();
	firstFrame = {};
	try
	{
		const ISimpleResourceLoader * loader = explicitLoader != nullptr
			? explicitLoader
			: CResourceHandler::get(ModScope::scopeBuiltin());
		if(!loader)
			return false;
		const auto resourceStream = loader->load(resource);
		if(!resourceStream)
			return false;
		auto rawData = resourceStream->readAll();
		if(rawData.second <= 0 || rawData.second > std::numeric_limits<int>::max())
			return false;

		sourceData = QByteArray(
			reinterpret_cast<const char *>(rawData.first.get()),
			static_cast<int>(rawData.second)
		);
		info = ResourceInfo();
		info.resource = resource;
		info.byteSize = rawData.second;
		info.animation = resource.getType() == EResType::ANIMATION;
		if(!info.animation)
		{
			if(!decodeImage(sourceData, firstFrame))
				return false;
			info.dimensions = firstFrame.size();
			info.frameCount = 1;
			return !firstFrame.isNull();
		}

		std::vector<std::pair<size_t, size_t>> parsed;
		QString error;
		if(!inspectDefAnimationFrameReferences(sourceData, parsed, error)
			|| parsed.empty())
		{
			return false;
		}
		references.reserve(parsed.size());
		for(const auto & [groupIndex, frameIndex] : parsed)
			references.push_back({groupIndex, frameIndex});

		int inspectedFrames = 0;
		if(inspectDefAnimation(
			   sourceData,
			   info.dimensions,
			   inspectedFrames,
			   error
		   ))
		{
			info.frameCount = inspectedFrames;
		}
		else
		{
			info.frameCount = static_cast<int>(references.size());
		}

		if(!decodeDefAnimationFrame(
			   sourceData,
			   references.front().groupIndex,
			   references.front().frameIndex,
			   firstFrame,
			   error
		   ))
		{
			return false;
		}
		info.dimensions = firstFrame.size();
		return !firstFrame.isNull();
	}
	catch(const std::exception & exception)
	{
		logGlobal->warn(
			"HD mod generation: failed to load preview snapshot for %s: %s",
			resource.getName(),
			exception.what()
		);
		return false;
	}
}

bool HighResModGenerator::decodeResourceFrame(
	const QByteArray & sourceData,
	const ResourceFrameReference & reference,
	QImage & frame
)
{
	frame = {};
	if(sourceData.isEmpty())
		return false;
	QString error;
	return decodeDefAnimationFrame(
		sourceData,
		reference.groupIndex,
		reference.frameIndex,
		frame,
		error
	);
}

bool HighResModGenerator::loadResourceFrame(
	const ResourcePath & resource,
	std::optional<size_t> groupIndex,
	std::optional<size_t> frameIndex,
	QImage & frame,
	ResourceInfo & info
)
{
	frame = {};
	try
	{
		const ISimpleResourceLoader * loader =
			CResourceHandler::get(ModScope::scopeBuiltin());
		if(!loader)
			return false;
		const auto resourceStream = loader->load(resource);
		if(!resourceStream)
			return false;
		auto rawData = resourceStream->readAll();
		if(rawData.second <= 0 || rawData.second > std::numeric_limits<int>::max())
			return false;

		const QByteArray data(
			reinterpret_cast<const char *>(rawData.first.get()),
			static_cast<int>(rawData.second)
		);
		info = ResourceInfo();
		info.resource = resource;
		info.byteSize = rawData.second;
		info.animation = resource.getType() == EResType::ANIMATION;
		if(!info.animation)
		{
			if(!decodeImage(data, frame))
				return false;
			info.dimensions = frame.size();
			info.frameCount = 1;
			return !frame.isNull();
		}

		std::vector<std::pair<size_t, size_t>> references;
		QString error;
		if(!inspectDefAnimationFrameReferences(data, references, error)
			|| references.empty())
		{
			return false;
		}
		const size_t selectedGroup =
			groupIndex.value_or(references.front().first);
		const size_t selectedFrame = frameIndex.value_or(0);
		const auto selected = std::find(
			references.cbegin(),
			references.cend(),
			std::pair{selectedGroup, selectedFrame}
		);
		if(selected == references.cend())
			return false;
		if(!inspectDefAnimation(
			   data,
			   info.dimensions,
			   info.frameCount,
			   error
		   ))
		{
			return false;
		}
		if(!decodeDefAnimationFrame(
			   data,
			   selected->first,
			   selected->second,
			   frame,
			   error
		   ))
		{
			return false;
		}
		info.dimensions = frame.size();
		return !frame.isNull();
	}
	catch(const std::exception & exception)
	{
		logGlobal->warn(
			"HD mod generation: failed to load preview frame for %s: %s",
			resource.getName(),
			exception.what()
		);
		return false;
	}
}

bool HighResModGenerator::loadResourceFrames(
	const ResourcePath & resource,
	std::map<size_t, std::vector<QImage>> & frames,
	ResourceInfo & info
)
{
	frames.clear();
	try
	{
		const ISimpleResourceLoader * loader = CResourceHandler::get(ModScope::scopeBuiltin());
		if(!loader)
			return false;
		const auto resourceStream = loader->load(resource);
		if(!resourceStream)
			return false;
		const auto rawData = resourceStream->readAll();
		if(rawData.second <= 0 || rawData.second > std::numeric_limits<int>::max())
			return false;

		const QByteArray data(
			reinterpret_cast<const char *>(rawData.first.get()),
			static_cast<int>(rawData.second)
		);
		return decodeResourceFramesData(
			data,
			resource,
			rawData.second,
			frames,
			info
		);
	}
	catch(const std::exception & exception)
	{
		logGlobal->warn(
			"HD mod generation: failed to load preview frames for %s: %s",
			resource.getName(),
			exception.what()
		);
		return false;
	}
}

bool HighResModGenerator::loadResourceFramesFromFile(
	const QString & path,
	const ResourcePath & resource,
	std::map<size_t, std::vector<QImage>> & frames,
	ResourceInfo & info
)
{
	frames.clear();
	try
	{
		const QFileInfo fileInfo(path);
		if(!fileInfo.isFile())
			return false;

		QByteArray data;
		qint64 byteSize = 0;
		const QString suffix = fileInfo.suffix().toLower();
		if(suffix == QStringLiteral("lod")
			|| suffix == QStringLiteral("pac")
			|| suffix == QStringLiteral("zip"))
		{
			if(resource.empty())
				return false;

			std::unique_ptr<CInputStream> stream;
			if(suffix == QStringLiteral("zip"))
			{
				const CZipLoader loader(
					std::string(),
					boost::filesystem::path(path.toStdWString())
				);
				if(!loader.existsResource(resource))
					return false;
				stream = loader.load(resource);
			}
			else
			{
				const CArchiveLoader loader(
					std::string(),
					boost::filesystem::path(path.toStdWString())
				);
				if(!loader.existsResource(resource))
					return false;
				stream = loader.load(resource);
			}
			const auto rawData = stream->readAll();
			byteSize = rawData.second;
			if(byteSize <= 0 || byteSize > std::numeric_limits<int>::max())
				return false;
			data = QByteArray(
				reinterpret_cast<const char *>(rawData.first.get()),
				static_cast<int>(byteSize)
			);
		}
		else
		{
			QFile file(path);
			if(!file.open(QIODevice::ReadOnly))
				return false;
			data = file.readAll();
			byteSize = data.size();
		}
		return decodeResourceFramesData(
			data,
			resource,
			byteSize,
			frames,
			info
		);
	}
	catch(const std::exception & exception)
	{
		logGlobal->warn(
			"HD mod generation: failed to load source %s from %s: %s",
			resource.getName(),
			path.toStdString(),
			exception.what()
		);
		return false;
	}
}

bool HighResModGenerator::decodeResourceFramesData(
	const QByteArray & data,
	const ResourcePath & resource,
	qint64 byteSize,
	std::map<size_t, std::vector<QImage>> & frames,
	ResourceInfo & info
)
{
	frames.clear();
	if(data.isEmpty())
		return false;

	info = ResourceInfo();
	info.resource = resource;
	info.byteSize = byteSize;
	info.animation = resource.getType() == EResType::ANIMATION;
	if(!info.animation)
	{
		QImage image;
		if(!decodeImage(data, image))
			return false;
		info.dimensions = image.size();
		info.frameCount = 1;
		frames[0].push_back(std::move(image));
		return true;
	}

	QString error;
	if(!decodeDefAnimation(data, frames, error) || frames.empty())
		return false;
	info.frameCount = 0;
	for(const auto & [index, groupFrames] : frames)
	{
		Q_UNUSED(index);
		info.frameCount += static_cast<int>(groupFrames.size());
	}
	const auto & firstGroup = frames.begin()->second;
	info.dimensions = firstGroup.empty() ? QSize() : firstGroup.front().size();
	return info.dimensions.isValid();
}

bool HighResModGenerator::resourceFrameReferences(
	const ResourcePath & resource,
	std::vector<ResourceFrameReference> & frames
)
{
	frames.clear();
	try
	{
		const ISimpleResourceLoader * loader = CResourceHandler::get(ModScope::scopeBuiltin());
		if(!loader)
			return false;
		const auto resourceStream = loader->load(resource);
		if(!resourceStream)
			return false;
		const auto rawData = resourceStream->readAll();
		if(rawData.second <= 0 || rawData.second > std::numeric_limits<int>::max())
			return false;

		const QByteArray data(
			reinterpret_cast<const char *>(rawData.first.get()),
			static_cast<int>(rawData.second)
		);
		if(resource.getType() != EResType::ANIMATION)
		{
			frames.push_back({0, 0});
			return !frames.empty();
		}

		std::vector<std::pair<size_t, size_t>> parsed;
		QString error;
		if(!inspectDefAnimationFrameReferences(data, parsed, error))
			return false;
		for(const auto & [groupIndex, frameIndex] : parsed)
		{
			frames.push_back({groupIndex, frameIndex});
		}
		return !frames.empty();
	}
	catch(const std::exception & exception)
	{
		logGlobal->warn(
			"HD mod generation: failed to enumerate frames for %s: %s",
			resource.getName(),
			exception.what()
		);
		return false;
	}
}
