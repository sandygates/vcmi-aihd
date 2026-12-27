/*
 * HighResAnimationCatalog.cpp, part of VCMI engine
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

#include "../../../common/HighResConfigPaths.h"
#include "../../composition/FlagPortComposer.h"
#include "../../composition/ForegroundComposer.h"
#include "../../resources/AdventureDirectionOverrides.h"

#include "lib/VCMIDirs.h"
#include "lib/filesystem/Filesystem.h"
#include "lib/json/JsonNode.h"
#include "lib/logging/CLogger.h"
#include "lib/modding/ModScope.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <map>
#include <optional>
#include <string>

namespace HighResGenerationInternal
{
const std::map<int, ResourcePath> & flagPortSourceAnimations()
{
	static const std::map<int, ResourcePath> sourceAnimations = []
	{
		std::map<int, ResourcePath> result;
		const ISimpleResourceLoader * loader = CResourceHandler::get(ModScope::scopeBuiltin());
		const ResourcePath objectsFile("DATA/OBJECTS.TXT", EResType::TEXT);
		if(!loader->existsResource(objectsFile))
		{
			logGlobal->warn("HD mod generation: DATA/Objects.txt is unavailable; FlagPort frames will use their original images");
			return result;
		}

		const auto rawData = loader->load(objectsFile)->readAll();
		const std::string text(reinterpret_cast<const char *>(rawData.first.get()), rawData.second);
		std::istringstream input(text);
		std::string line;
		while(std::getline(input, line))
		{
			boost::trim(line);
			if(line.empty())
				continue;

			std::vector<std::string> tokens;
			boost::split(tokens, line, boost::is_space(), boost::token_compress_on);
			if(tokens.size() < 9)
				continue;

			try
			{
				constexpr int h3ObjectIdCreatureGenerator1 = 17; // Obj::CREATURE_GENERATOR1
				if(std::stoi(tokens[5]) != h3ObjectIdCreatureGenerator1)
					continue;

				const int subID = std::stoi(tokens[6]);
				const ResourcePath animation("SPRITES/" + tokens[0], EResType::ANIMATION);
				if(loader->existsResource(animation))
					result.try_emplace(subID, animation);
			}
			catch(const std::exception & exception)
			{
				throw std::runtime_error(
					"Invalid DATA/Objects.txt row for FlagPort frame mapping: "
					+ line
					+ " ("
					+ exception.what()
					+ ")"
				);
			}
		}

		// FlagPort's built-in frame order differs from Objects.txt subIDs for these dwellings.
		const auto assignOverride = [loader, &result](int frame, const char * animationName)
		{
			const ResourcePath animation("SPRITES/" + std::string(animationName), EResType::ANIMATION);
			if(loader->existsResource(animation))
				result[frame] = animation;
			else
				logGlobal->warn("HD mod generation: missing FlagPort override animation %s", animationName);
		};
		assignOverride(7, "AVG2ELA.DEF");
		assignOverride(13, "AVG2ELE.DEF");
		assignOverride(16, "AVG2ELF.DEF");
		assignOverride(14, "AVGPIT0.DEF");
		assignOverride(19, "AVGORCG0.DEF");
		assignOverride(39, "AVGWOLF0.DEF");
		assignOverride(40, "AVGEFRE0.DEF");
		assignOverride(72, "AVGWATR0.DEF");

		return result;
	}();
	return sourceAnimations;
}

struct AdventureAnimationSourceInfo
{
	ResourcePath source;
	int creatureId = -1;
	std::string creature;
};

std::map<std::string, AdventureAnimationSourceInfo> adventureAnimationCatalog()
{
	std::map<std::string, AdventureAnimationSourceInfo> result;
	const ISimpleResourceLoader * loader = CResourceHandler::get(ModScope::scopeBuiltin());
	if(!loader)
		return result;

	std::map<int, std::pair<ResourcePath, std::string>> combatAnimations;
	QStringList configDirectories = {
		HighResConfigPaths::configDirectory(),
		QDir(QCoreApplication::applicationDirPath()).filePath("config")
	};
	for(const auto & dataPath : VCMIDirs::get().dataPaths())
		configDirectories.push_back(pathToQString(dataPath / "config"));
	configDirectories.removeDuplicates();

	for(const QString & configDirectory : configDirectories)
	{
		if(!QDir(configDirectory).exists())
			continue;

		QDirIterator iterator(
			QDir(configDirectory).filePath("creatures"),
			{"*.json"},
			QDir::Files,
			QDirIterator::Subdirectories
		);
		while(iterator.hasNext())
		{
			QFile file(iterator.next());
			if(!file.open(QIODevice::ReadOnly))
				continue;

			try
			{
				const QByteArray data = file.readAll();
				const JsonNode config(data.constData(), data.size(), file.fileName().toStdString());
				for(const auto & [identifier, creature] : config.Struct())
				{
					const std::optional<int> index = indexedEntity(creature);
					const JsonNode & animation = creature["graphics"]["animation"];
					if(!index || !animation.isString())
						continue;

					const ResourcePath source("SPRITES/" + animation.String(), EResType::ANIMATION);
					if(loader->existsResource(source))
						combatAnimations.try_emplace(*index, source, identifier);
				}
			}
			catch(const std::exception & exception)
			{
				logGlobal->warn(
					"HD mod generation: failed to read creature animation from %s: %s",
					file.fileName().toStdString(),
					exception.what()
				);
			}
		}
	}

	const ResourcePath objectsFile("DATA/OBJECTS.TXT", EResType::TEXT);
	if(!loader->existsResource(objectsFile))
	{
		logGlobal->warn("HD mod generation: DATA/Objects.txt is unavailable; adventure animations will use their original images");
		return result;
	}

	const auto rawData = loader->load(objectsFile)->readAll();
	const std::string text(reinterpret_cast<const char *>(rawData.first.get()), rawData.second);
	std::istringstream input(text);
	std::string line;
	while(std::getline(input, line))
	{
		boost::trim(line);
		if(line.empty())
			continue;

		std::vector<std::string> tokens;
		boost::split(tokens, line, boost::is_space(), boost::token_compress_on);
		if(tokens.size() < 9)
			continue;

		try
		{
			constexpr int h3ObjectIdMonster = 54; // Obj::MONSTER
			if(std::stoi(tokens[5]) != h3ObjectIdMonster)
				continue;

			const auto source = combatAnimations.find(std::stoi(tokens[6]));
			if(source == combatAnimations.end())
				continue;

			const ResourcePath animation("SPRITES/" + tokens[0], EResType::ANIMATION);
			if(loader->existsResource(animation))
				result.emplace(
					QString::fromStdString(animation.getName()).toUpper().toStdString(),
					AdventureAnimationSourceInfo{
						source->second.first,
						std::stoi(tokens[6]),
						source->second.second
					}
				);
		}
		catch(const std::exception & exception)
		{
			throw std::runtime_error(
				"Invalid DATA/Objects.txt row for adventure animation mapping: "
				+ line
				+ " ("
				+ exception.what()
				+ ")"
			);
		}
	}

	logGlobal->info("HD mod generation: resolved %u adventure animation sources", result.size());
	return result;
}

std::map<std::string, ResourcePath> adventureAnimationSources()
{
	std::map<std::string, ResourcePath> result;
	for(const auto & [animation, info] : adventureAnimationCatalog())
		result.emplace(animation, info.source);
	return result;
}

std::map<std::string, AdventureFrameMappingConfig> loadAdventureFrameMappings()
{
	std::map<std::string, AdventureFrameMappingConfig> result;
	QStringList configDirectories = {
		HighResConfigPaths::configDirectory(),
		QDir(QCoreApplication::applicationDirPath()).filePath("config")
	};
	for(const auto & dataPath : VCMIDirs::get().dataPaths())
		configDirectories.push_back(pathToQString(dataPath / "config"));
	configDirectories.removeDuplicates();

	for(const QString & configDirectory : configDirectories)
	{
		QFile file(QDir(configDirectory).filePath("highres-adventure-frame-mappings.json"));
		if(!file.exists())
			continue;
		if(!file.open(QIODevice::ReadOnly))
		{
			logGlobal->warn(
				"HD mod generation: failed to open adventure frame mappings from %s",
				file.fileName().toStdString()
			);
			return result;
		}

		QJsonParseError parseError;
		const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
		if(parseError.error != QJsonParseError::NoError || !document.isObject())
		{
			logGlobal->warn(
				"HD mod generation: invalid adventure frame mappings in %s: %s",
				file.fileName().toStdString(),
				parseError.errorString().toStdString()
			);
			return result;
		}

		for(const QJsonValue & resourceValue : document.object().value("resources").toArray())
		{
			const QJsonObject resource = resourceValue.toObject();
			const QString mapAnimation = resource.value("mapAnimation").toString();
			const QString combatAnimation = resource.value("combatAnimation").toString();
			if(mapAnimation.isEmpty() || combatAnimation.isEmpty())
				continue;

			AdventureFrameMappingConfig mapping;
			mapping.source = ResourcePath(
				combatAnimation.startsWith("SPRITES/")
					? combatAnimation.toStdString()
					: "SPRITES/" + combatAnimation.toStdString(),
				EResType::ANIMATION
			);
			mapping.horizontalFlip = resource.value("horizontalFlip").toBool(false);
			for(const QJsonValue & frameValue : resource.value("mappings").toArray())
			{
				const QJsonObject frame = frameValue.toObject();
				const int mapFrame = frame.value("mapFrame").toInt(-1);
				if(mapFrame < 0)
					continue;

				std::optional<std::pair<size_t, size_t>> source;
				const QJsonValue sourceValue = frame.value("source");
				if(sourceValue.isObject())
				{
					const QJsonObject sourceObject = sourceValue.toObject();
					const int group = sourceObject.value("group").toInt(-1);
					const int sourceFrame = sourceObject.value("frame").toInt(-1);
					if(group >= 0 && sourceFrame >= 0)
					{
						source = std::pair{
							static_cast<size_t>(group),
							static_cast<size_t>(sourceFrame)
						};
					}
				}

				QJsonArray duplicateFrames = frame.value("duplicateMapFrames").toArray();
				if(duplicateFrames.isEmpty())
					duplicateFrames.append(mapFrame);
				for(const QJsonValue & duplicateValue : duplicateFrames)
				{
					const int duplicateFrame = duplicateValue.toInt(-1);
					if(duplicateFrame >= 0)
						mapping.frames[static_cast<size_t>(duplicateFrame)] = source;
				}
			}
			if(!mapping.frames.empty())
				result[mapAnimation.toUpper().toStdString()] = std::move(mapping);
		}
		logGlobal->info(
			"HD mod generation: loaded %u adventure frame mappings from %s",
			static_cast<unsigned>(result.size()),
			file.fileName().toStdString()
		);
		return result;
	}
	return result;
}

const std::map<std::string, AdventureFrameMappingConfig> & adventureFrameMappings()
{
	static const std::map<std::string, AdventureFrameMappingConfig> mappings = loadAdventureFrameMappings();
	return mappings;
}

const AdventureFrameMappingConfig * adventureFrameMapping(const ResourcePath & resource)
{
	const auto & mappings = adventureFrameMappings();
	const auto mapping = mappings.find(
		QString::fromStdString(resource.getName()).toUpper().toStdString()
	);
	return mapping == mappings.end() ? nullptr : &mapping->second;
}

std::optional<ResourcePath> adventureAnimationSource(const ResourcePath & resource)
{
	static const std::map<std::string, ResourcePath> sources = adventureAnimationSources();
	const auto source = sources.find(QString::fromStdString(resource.getName()).toUpper().toStdString());
	if(source == sources.end())
		return std::nullopt;
	return source->second;
}

std::optional<bool> adventureHorizontalFlipOverride(const ResourcePath & resource)
{
	return HighResAdventureDirection::overrideFor(
		QString::fromStdString(resource.getName()).toUpper().toStdString()
	);
}

ResourcePath animationResourceFromJson(const QString & value)
{
	QString name = value;
	if(name.endsWith(".DEF", Qt::CaseInsensitive))
		name.chop(4);
	if(!name.startsWith("SPRITES/", Qt::CaseInsensitive))
		name.prepend("SPRITES/");
	return ResourcePath(name.toStdString(), EResType::ANIMATION);
}

UnSpecialtyFrameMappingConfig loadUnSpecialtyFrameMappings()
{
	UnSpecialtyFrameMappingConfig result;
	QStringList configDirectories = {
		HighResConfigPaths::configDirectory(),
		QDir(QCoreApplication::applicationDirPath()).filePath("config")
	};
	for(const auto & dataPath : VCMIDirs::get().dataPaths())
		configDirectories.push_back(pathToQString(dataPath / "config"));
	configDirectories.removeDuplicates();

	for(const QString & configDirectory : configDirectories)
	{
		QFile file(QDir(configDirectory).filePath("highres-un-specialty-frame-mappings.json"));
		if(!file.exists())
			continue;
		if(!file.open(QIODevice::ReadOnly))
		{
			logGlobal->warn(
				"HD mod generation: failed to open UN specialty frame mappings from %s",
				file.fileName().toStdString()
			);
			return result;
		}

		QJsonParseError parseError;
		const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
		if(parseError.error != QJsonParseError::NoError || !document.isObject())
		{
			logGlobal->warn(
				"HD mod generation: invalid UN specialty frame mappings in %s: %s",
				file.fileName().toStdString(),
				parseError.errorString().toStdString()
			);
			return result;
		}

		const QJsonObject root = document.object();
		const QJsonObject background = root.value("background").toObject();
		const int backgroundGroup = background.value("group").toInt(-1);
		const int backgroundFrame = background.value("frame").toInt(-1);
		const QString backgroundAnimation = background.value("animation").toString();
		if(
			backgroundGroup >= 0
			&& backgroundFrame >= 0
			&& !backgroundAnimation.isEmpty()
		)
		{
			result.background = animationResourceFromJson(backgroundAnimation);
			result.backgroundFrame = {
				static_cast<size_t>(backgroundGroup),
				static_cast<size_t>(backgroundFrame)
			};
		}

		for(const QJsonValue & frameValue : root.value("frames").toArray())
		{
			const QJsonObject frame = frameValue.toObject();
			const int targetFrame = frame.value("frame").toInt(-1);
			const int group = frame.value("group").toInt(-1);
			const int sourceFrame = frame.value("sourceFrame").toInt(-1);
			const QString animation = frame.value("animation").toString();
			if(targetFrame < 0 || group < 0 || sourceFrame < 0 || animation.isEmpty())
				continue;
			result.frames[static_cast<size_t>(targetFrame)] = UnSpecialtyFrameSource{
				animationResourceFromJson(animation),
				{
					static_cast<size_t>(group),
					static_cast<size_t>(sourceFrame)
				}
			};
		}

		logGlobal->info(
			"HD mod generation: loaded %u UN specialty frame mappings from %s",
			static_cast<unsigned>(result.frames.size()),
			file.fileName().toStdString()
		);
		return result;
	}
	return result;
}

const UnSpecialtyFrameMappingConfig & unSpecialtyFrameMappings()
{
	static const UnSpecialtyFrameMappingConfig mappings = loadUnSpecialtyFrameMappings();
	return mappings;
}

const UnSpecialtyFrameSource * unSpecialtyFrameMapping(size_t frame)
{
	const auto & mappings = unSpecialtyFrameMappings();
	const auto mapping = mappings.frames.find(frame);
	return mapping == mappings.frames.end() ? nullptr : &mapping->second;
}
}

namespace HighResGenerationInternal
{
bool buildAnimationMappingReviewData(
	HighResModGenerator::AnimationMappingReview & review,
	QString & error,
	const std::function<void(int, int)> & progress
)
{
	review.data = {};
	review.assets.clear();
	const ISimpleResourceLoader * loader = CResourceHandler::get(ModScope::scopeBuiltin());
	if(!loader)
	{
		error = QStringLiteral("Built-in resources are unavailable.");
		return false;
	}

	const auto catalog = adventureAnimationCatalog();
	if(catalog.empty())
	{
		error = QStringLiteral("No adventure animation pairs were found.");
		return false;
	}

	const auto savedMappings = loadAdventureFrameMappings();
	const auto frameOrder = [](const std::map<size_t, std::vector<QImage>> & frames)
	{
		std::vector<std::pair<size_t, size_t>> result;
		for(const auto & [group, groupFrames] : frames)
		{
			for(size_t frame = 0; frame < groupFrames.size(); ++frame)
				result.emplace_back(group, frame);
		}
		return result;
	};
	const auto cropFrames = [](const std::vector<QImage> & images)
	{
		std::vector<QImage> result;
		result.reserve(images.size());
		QRect bounds;
		for(const QImage & image : images)
		{
			const QRect imageBounds = alphaBoundingRect(image);
			if(!imageBounds.isEmpty())
				bounds = bounds.isNull() ? imageBounds : bounds.united(imageBounds);
		}
		if(bounds.isEmpty())
			return images;

		const int padding = std::max(2, qRound(std::max(bounds.width(), bounds.height()) * 0.04));
		const QRect crop = bounds.adjusted(-padding, -padding, padding, padding)
			.intersected(images.front().rect());
		for(const QImage & image : images)
			result.push_back(image.copy(crop));
		return result;
	};
	const auto encodePng = [](const QImage & image)
	{
		QByteArray data;
		QBuffer buffer(&data);
		buffer.open(QIODevice::WriteOnly);
		image.save(&buffer, "PNG");
		return data;
	};

	QJsonArray resources;
	int resourceIndex = 0;
	for(const auto & [animationName, sourceInfo] : catalog)
	{
		const ResourcePath targetResource(animationName, EResType::ANIMATION);
		const ResourcePath sourceResource = sourceInfo.source;
		QByteArray targetData;
		QByteArray sourceData;
		const auto rawTarget = loader->load(targetResource);
		const auto rawSource = loader->load(sourceResource);
		if(!rawTarget || !rawSource)
			continue;
		const auto targetBytes = rawTarget->readAll();
		const auto sourceBytes = rawSource->readAll();
		if(
			targetBytes.second <= 0
			|| sourceBytes.second <= 0
			|| targetBytes.second > std::numeric_limits<int>::max()
			|| sourceBytes.second > std::numeric_limits<int>::max()
		)
		{
			continue;
		}

		targetData = QByteArray(
			reinterpret_cast<const char *>(targetBytes.first.get()),
			static_cast<int>(targetBytes.second)
		);
		sourceData = QByteArray(
			reinterpret_cast<const char *>(sourceBytes.first.get()),
			static_cast<int>(sourceBytes.second)
		);

		std::map<size_t, std::vector<QImage>> targetFrames;
		std::map<size_t, std::vector<QImage>> sourceFrames;
		QString decodeError;
		if(
			!decodeDefAnimation(targetData, targetFrames, decodeError)
			|| !decodeDefAnimation(sourceData, sourceFrames, decodeError)
		)
		{
			logGlobal->warn(
				"HD animation mapping: failed to decode %s or %s: %s",
				targetResource.getName(),
				sourceResource.getName(),
				decodeError.toStdString()
			);
			continue;
		}

		const auto targetOrder = frameOrder(targetFrames);
		if(targetOrder.empty())
			continue;

		std::map<QByteArray, size_t> hashCounts;
		std::map<QByteArray, std::vector<size_t>> targetIndicesByHash;
		std::vector<QByteArray> targetHashes;
		targetHashes.reserve(targetOrder.size());
		for(size_t index = 0; index < targetOrder.size(); ++index)
		{
			const auto & [group, frame] = targetOrder[index];
			const QByteArray hash = frameContentHash(targetFrames.at(group).at(frame));
			targetHashes.push_back(hash);
			++hashCounts[hash];
			targetIndicesByHash[hash].push_back(index);
		}
		const auto modal = std::max_element(
			hashCounts.begin(),
			hashCounts.end(),
			[](const auto & lhs, const auto & rhs)
			{
				return lhs.second < rhs.second;
			}
		);

		std::vector<std::optional<std::pair<size_t, size_t>>> mappingByIndex;
		bool horizontalFlip = false;
		double directionConfidence = 0.0;
		const auto configuredMapping = savedMappings.find(animationName);
		if(configuredMapping != savedMappings.end())
		{
			mappingByIndex.resize(targetOrder.size());
			horizontalFlip = configuredMapping->second.horizontalFlip;
			directionConfidence = 1.0;
			for(size_t index = 0; index < targetOrder.size(); ++index)
			{
				const auto frame = configuredMapping->second.frames.find(targetOrder[index].second);
				if(frame != configuredMapping->second.frames.end())
					mappingByIndex[index] = frame->second;
			}
		}
		else
		{
			const AdventureFrameMapping automatic = mapAdventureFrames(
				targetFrames,
				targetOrder,
				sourceFrames,
				adventureHorizontalFlipOverride(targetResource)
			);
			mappingByIndex = automatic.frames;
			horizontalFlip = automatic.horizontalFlip;
			directionConfidence = automatic.directionConfidence;
		}

		const QString assetPrefix = QStringLiteral("assets/%1/")
			.arg(resourceIndex, 3, 10, QLatin1Char('0'));
		QJsonArray mapFrames;
		std::set<QByteArray> emittedHashes;
		std::vector<QImage> croppedTargetOrder;
		for(const auto & [group, frame] : targetOrder)
			croppedTargetOrder.push_back(targetFrames.at(group).at(frame));
		croppedTargetOrder = cropFrames(croppedTargetOrder);
		for(size_t index = 0; index < targetOrder.size(); ++index)
		{
			const QByteArray & hash = targetHashes[index];
			if(!emittedHashes.insert(hash).second)
				continue;

			QJsonArray duplicateFrames;
			for(const size_t duplicateIndex : targetIndicesByHash.at(hash))
				duplicateFrames.append(static_cast<int>(targetOrder[duplicateIndex].second));

			const QImage & image = croppedTargetOrder[index];
			const QString assetName = assetPrefix
				+ QStringLiteral("map/%1.png").arg(targetOrder[index].second);
			review.assets.insert(assetName, encodePng(image));
			QJsonObject mapFrame{
				{"hash", QString::fromLatin1(hash.toHex())},
				{"mapFrame", static_cast<int>(targetOrder[index].second)},
				{"mapFrames", duplicateFrames},
				{"mapAsset", assetName},
				{"isIdle", hash == modal->first},
				{"width", image.width()},
				{"height", image.height()}
			};
			if(index < mappingByIndex.size() && mappingByIndex[index])
			{
				mapFrame["current"] = QJsonObject{
					{"group", static_cast<int>(mappingByIndex[index]->first)},
					{"frame", static_cast<int>(mappingByIndex[index]->second)}
				};
			}
			else
				mapFrame["current"] = QJsonValue::Null;
			mapFrames.append(mapFrame);
		}

		std::map<QByteArray, std::vector<std::pair<size_t, size_t>>> candidateOccurrences;
		for(const auto & [group, groupFrames] : sourceFrames)
		{
			for(size_t frame = 0; frame < groupFrames.size(); ++frame)
			{
				candidateOccurrences[frameContentHash(groupFrames[frame])]
					.emplace_back(group, frame);
			}
		}

		QJsonArray candidateGroups;
		for(const auto & [group, groupFrames] : sourceFrames)
		{
			if(groupFrames.empty())
				continue;

			std::vector<QImage> displayedFrames = cropFrames(groupFrames);
			QJsonArray frames;
			for(size_t frame = 0; frame < displayedFrames.size(); ++frame)
			{
				const QImage & image = displayedFrames[frame];
				const QString assetName = assetPrefix
					+ QStringLiteral("candidate/%1-%2.png")
						.arg(group)
						.arg(frame);
				review.assets.insert(assetName, encodePng(image));

				const QByteArray hash = frameContentHash(groupFrames[frame]);
				QJsonArray duplicates;
				for(const auto & [duplicateGroup, duplicateFrame] : candidateOccurrences.at(hash))
				{
					if(duplicateGroup == group && duplicateFrame == frame)
						continue;
					duplicates.append(QJsonObject{
						{"group", static_cast<int>(duplicateGroup)},
						{"frame", static_cast<int>(duplicateFrame)}
					});
				}
				frames.append(QJsonObject{
					{"frame", static_cast<int>(frame)},
					{"asset", assetName},
					{"width", image.width()},
					{"height", image.height()},
					{"duplicates", duplicates}
				});
			}
			static const std::array<const char *, 22> groupNames = {
				"MOVING",
				"MOUSEON",
				"HOLDING",
				"HITTED",
				"DEFENCE",
				"DEATH",
				"DEATH_RANGED",
				"TURN_L",
				"TURN_R",
				"UNUSED_9",
				"UNUSED_10",
				"ATTACK_UP",
				"ATTACK_FRONT",
				"ATTACK_DOWN",
				"SHOOT_UP",
				"SHOOT_FRONT",
				"SHOOT_DOWN",
				"SPECIAL_UP",
				"SPECIAL_FRONT",
				"SPECIAL_DOWN",
				"MOVE_START",
				"MOVE_END"
			};
			const QString groupName = group < groupNames.size()
				? QString::fromLatin1(groupNames[group])
				: QString::number(group);
			candidateGroups.append(QJsonObject{
				{"group", static_cast<int>(group)},
				{"name", groupName},
				{"frames", frames}
			});
		}

		int combatGroup = 0;
		for(const auto & frame : mappingByIndex)
		{
			if(frame)
			{
				combatGroup = static_cast<int>(frame->first);
				break;
			}
		}
		resources.append(QJsonObject{
			{"id", sourceInfo.creatureId},
			{"name", QString::fromStdString(sourceInfo.creature)},
			{"mapAnimation", QString::fromStdString(targetResource.getName())},
			{"combatAnimation", QString::fromStdString(sourceResource.getName())},
			{"combatGroup", combatGroup},
			{"status", QStringLiteral("ok")},
			{"score", configuredMapping != savedMappings.end() ? 1.0 : 0.5},
			{"directionConfidence", directionConfidence},
			{"horizontalFlip", horizontalFlip},
			{"flags", QJsonArray()},
			{"mapFrames", mapFrames},
			{"candidateGroups", candidateGroups}
		});
		++resourceIndex;
		if(progress)
			progress(resourceIndex, static_cast<int>(catalog.size()));
	}

	if(resources.isEmpty())
	{
		error = QStringLiteral("No readable adventure animations were found.");
		return false;
	}

	review.data = QJsonObject{
		{"generatedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
		{"count", resources.size()},
		{"creatures", resources}
	};
	return true;
}

}

bool HighResModGenerator::buildAnimationMappingReview(
	HighResGeneration::AnimationMappingReview & review,
	QString & error,
	const std::function<void(int, int)> & progress
)
{
	return HighResGenerationInternal::buildAnimationMappingReviewData(review, error, progress);
}
