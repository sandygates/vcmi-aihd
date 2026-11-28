/*
 * HighResResourceCategoryRules.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "HighResResourceCategoryRules.h"

#include "../internal/HighResGenerationInternal.h"

#include "../../../../lib/VCMIDirs.h"
#include "../../../../lib/constants/EntityIdentifiers.h"
#include "../../../../lib/filesystem/Filesystem.h"
#include "../../../../lib/json/JsonNode.h"
#include "../../../../lib/logging/CLogger.h"
#include "../../../../lib/mapping/MapFeaturesH3M.h"
#include "../../../../lib/mapping/MapFormat.h"
#include "../../../../lib/modding/ModScope.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

using namespace HighResGenerationInternal;

namespace HighResResourceCategoryRules
{

HighResGeneration::EResourceCategory categoryForUsage(const ResourceCategoryInfo & usage, bool semanticOnly)
{
	if(!semanticOnly && usage.usedByExpansion && !usage.usedByBase)
		return HighResGeneration::EResourceCategory::EXPANSION;
	return usage.category;
}

QString normalizedConfigKey(const std::string & key)
{
	QString result;
	for(const QChar character : QString::fromStdString(key))
	{
		if(character.isLetterOrNumber())
			result.append(character.toLower());
	}
	return result;
}

bool isVisualGroupKey(const std::string & key)
{
	static const std::set<QString> groups = {
		QStringLiteral("creaturebackground"),
		QStringLiteral("graphics"),
		QStringLiteral("images"),
		QStringLiteral("portraits"),
		QStringLiteral("sprites")
	};
	return groups.contains(normalizedConfigKey(key));
}

bool isVisualResourceKey(const std::string & key)
{
	static const std::set<QString> keys = {
		QStringLiteral("animation"),
		QStringLiteral("animationfile"),
		QStringLiteral("battleimage"),
		QStringLiteral("boat"),
		QStringLiteral("buildingsicons"),
		QStringLiteral("campaignbonus"),
		QStringLiteral("editoranimation"),
		QStringLiteral("file"),
		QStringLiteral("graphics"),
		QStringLiteral("guildbackground"),
		QStringLiteral("guildwindow"),
		QStringLiteral("hallbackground"),
		QStringLiteral("icon"),
		QStringLiteral("iconbook"),
		QStringLiteral("iconeffect"),
		QStringLiteral("iconimmune"),
		QStringLiteral("iconlarge"),
		QStringLiteral("iconscroll"),
		QStringLiteral("iconscenariobonus"),
		QStringLiteral("iconsmall"),
		QStringLiteral("image"),
		QStringLiteral("large"),
		QStringLiteral("map"),
		QStringLiteral("medium"),
		QStringLiteral("projectile"),
		QStringLiteral("scenariobonus"),
		QStringLiteral("small"),
		QStringLiteral("tavernvideo"),
		QStringLiteral("townbackground")
	};
	return keys.contains(normalizedConfigKey(key));
}

std::optional<EResType> visualResourceType(const std::string & value, const std::string & key, bool context)
{
	QString resource = QString::fromStdString(value).trimmed();
	if(resource.isEmpty()
		|| resource.compare(QStringLiteral("default"), Qt::CaseInsensitive) == 0
		|| resource.compare(QStringLiteral("none"), Qt::CaseInsensitive) == 0)
	{
		return std::nullopt;
	}

	const int frameSeparator = resource.indexOf(':');
	if(frameSeparator >= 0)
	{
		const QString suffix = resource.mid(frameSeparator + 1);
		if(std::all_of(suffix.begin(), suffix.end(), [](QChar character)
		{
			return character.isDigit() || character == ':';
		}))
		{
			resource.truncate(frameSeparator);
		}
	}

	const QString extension = QFileInfo(resource).suffix().toLower();
	if(extension == QStringLiteral("def"))
		return EResType::ANIMATION;

	static const std::set<QString> imageExtensions = {
		QStringLiteral("bmp"),
		QStringLiteral("gif"),
		QStringLiteral("jpeg"),
		QStringLiteral("jpg"),
		QStringLiteral("pcx"),
		QStringLiteral("png"),
		QStringLiteral("tga")
	};
	if(imageExtensions.contains(extension))
		return EResType::IMAGE;

	if(!context && !isVisualResourceKey(key))
		return std::nullopt;

	const QString normalizedKey = normalizedConfigKey(key);
	if(normalizedKey.contains(QStringLiteral("animation")) || normalizedKey == QStringLiteral("battleimage"))
		return EResType::ANIMATION;
	return EResType::IMAGE;
}

HighResGeneration::EResourceCategory categoryForConfigFile(const QString & relativePath)
{
	QString path = relativePath.toLower();
	if(path.endsWith(QStringLiteral(".json")))
		path.chop(5);
	const auto startsWith = [&path](const QString & prefix)
	{
		return path == prefix || path.startsWith(prefix + QLatin1Char('/'));
	};

	if(startsWith(QStringLiteral("creatures")))
		return HighResGeneration::EResourceCategory::CREATURES;
	if(startsWith(QStringLiteral("heroes")))
		return HighResGeneration::EResourceCategory::HERO_PORTRAITS;
	if(startsWith(QStringLiteral("heroclasses")))
		return HighResGeneration::EResourceCategory::HERO_ANIMATIONS;
	if(startsWith(QStringLiteral("factions")))
		return HighResGeneration::EResourceCategory::TOWNS;
	if(startsWith(QStringLiteral("buildingslibrary")))
		return HighResGeneration::EResourceCategory::BUILDINGS;
	if(startsWith(QStringLiteral("objects/dwellings")))
		return HighResGeneration::EResourceCategory::DWELLINGS;
	if(startsWith(QStringLiteral("objects")))
		return HighResGeneration::EResourceCategory::MAP_OBJECTS;
	if(startsWith(QStringLiteral("artifacts")))
		return HighResGeneration::EResourceCategory::ARTIFACTS;
	if(startsWith(QStringLiteral("resources")))
		return HighResGeneration::EResourceCategory::RESOURCES;
	if(startsWith(QStringLiteral("spells")) || startsWith(QStringLiteral("spellschools"))
		|| startsWith(QStringLiteral("battles_graphics")))
		return HighResGeneration::EResourceCategory::SPELLS;
	if(startsWith(QStringLiteral("skills")))
		return HighResGeneration::EResourceCategory::SKILLS;
	if(startsWith(QStringLiteral("battlefields")))
		return HighResGeneration::EResourceCategory::BATTLEFIELDS;
	if(startsWith(QStringLiteral("widgets")) || startsWith(QStringLiteral("mainmenu"))
		|| startsWith(QStringLiteral("cursors")) || startsWith(QStringLiteral("fonts"))
		|| startsWith(QStringLiteral("keybindingsconfig")))
		return HighResGeneration::EResourceCategory::INTERFACE;
	if(startsWith(QStringLiteral("campaign")) || startsWith(QStringLiteral("campaignsets"))
		|| startsWith(QStringLiteral("campaignoverrides")) || startsWith(QStringLiteral("campaignregions")))
		return HighResGeneration::EResourceCategory::CAMPAIGNS;
	if(startsWith(QStringLiteral("terrain")) || startsWith(QStringLiteral("terrains"))
		|| startsWith(QStringLiteral("roads")) || startsWith(QStringLiteral("rivers"))
		|| startsWith(QStringLiteral("biomes")) || startsWith(QStringLiteral("maplayers"))
		|| startsWith(QStringLiteral("obstacles")))
		return HighResGeneration::EResourceCategory::TERRAIN;
	return HighResGeneration::EResourceCategory::OTHER;
}

HighResGeneration::EResourceCategory refineConfigCategory(
	HighResGeneration::EResourceCategory category,
	const QString & entity,
	const std::vector<std::string> & keys
)
{
	const auto hasKey = [&keys](const QString & expected)
	{
		return std::any_of(keys.begin(), keys.end(), [&expected](const std::string & key)
		{
			return normalizedConfigKey(key) == expected;
		});
	};
	const auto hasKeyPrefix = [&keys](const QString & prefix)
	{
		return std::any_of(keys.begin(), keys.end(), [&prefix](const std::string & key)
		{
			return normalizedConfigKey(key).startsWith(prefix);
		});
	};

	if(category == HighResGeneration::EResourceCategory::TOWNS
	   && (hasKeyPrefix(QStringLiteral("dwelling")) || hasKeyPrefix(QStringLiteral("horde"))))
	{
		return HighResGeneration::EResourceCategory::DWELLINGS;
	}
	if(category == HighResGeneration::EResourceCategory::TOWNS
		&& (hasKey(QStringLiteral("structures")) || hasKey(QStringLiteral("buildings"))))
	{
		return HighResGeneration::EResourceCategory::BUILDINGS;
	}
	if(category == HighResGeneration::EResourceCategory::MAP_OBJECTS
	   && entity.toLower() == QStringLiteral("randomhero") && hasKey(QStringLiteral("animation")))
	{
		return HighResGeneration::EResourceCategory::HERO_ANIMATIONS;
	}

	if(category != HighResGeneration::EResourceCategory::MAP_OBJECTS)
		return category;

	const QString normalizedEntity = entity.toLower();
	if(normalizedEntity.contains(QStringLiteral("mine")))
		return HighResGeneration::EResourceCategory::MINES;
	if(normalizedEntity == QStringLiteral("resource") || normalizedEntity == QStringLiteral("randomresource"))
		return HighResGeneration::EResourceCategory::RESOURCES;
	if(normalizedEntity.contains(QStringLiteral("dwelling")) || normalizedEntity == QStringLiteral("refugeecamp"))
		return HighResGeneration::EResourceCategory::DWELLINGS;
	if(normalizedEntity.contains(QStringLiteral("artifact")))
		return HighResGeneration::EResourceCategory::ARTIFACTS;
	if(normalizedEntity.contains(QStringLiteral("boat")))
		return HighResGeneration::EResourceCategory::BOATS;
	return category;
}

void addResourceCategory(
	ResourceCategoryMap & result,
	const std::string & name,
	EResType type,
	HighResGeneration::EResourceCategory category,
	EContentOrigin origin
)
{
	try
	{
		const ResourcePath resource(name, type);
		const auto addUsage = [&result, category, origin](const ResourceCategoryKey & key)
		{
			const auto [iterator, inserted] = result.try_emplace(key);
			if(inserted)
				iterator->second.category = category;
			if(origin == EContentOrigin::BASE)
				iterator->second.usedByBase = true;
			else
				iterator->second.usedByExpansion = true;
		};
		addUsage(ResourceCategoryKey{resource.getName(), type});

		const std::string & normalized = resource.getName();
		const size_t separator = normalized.find_last_of('/');
		if(separator != std::string::npos)
			addUsage(ResourceCategoryKey{normalized.substr(separator + 1), type});
	}
	catch(const std::exception & exception)
	{
		logGlobal->warn("HD mod generation: invalid resource path '%s': %s", name, exception.what());
	}
}

bool containsEntityIdentifier(const JsonNode & node, const std::set<std::string> & identifiers)
{
	if(node.isString())
		return identifiers.contains(node.String());

	if(node.isStruct())
	{
		return std::any_of(node.Struct().begin(), node.Struct().end(), [&identifiers](const auto & entry)
		{
			return containsEntityIdentifier(entry.second, identifiers);
		});
	}

	if(node.isVector())
	{
		return std::any_of(node.Vector().begin(), node.Vector().end(), [&identifiers](const JsonNode & entry)
		{
			return containsEntityIdentifier(entry, identifiers);
		});
	}
	return false;
}

struct ExpansionConfigContext
{
	MapFormatFeaturesH3M roeFeatures;
	std::set<std::string> creatures;
};

bool isExpansionCampaignRegion(const QString & entity)
{
	static const QSet<QString> regions = {
		QStringLiteral("dragonSlayer"),
		QStringLiteral("foolhardyWaywardness"),
		QStringLiteral("festivalOfLife"),
		QStringLiteral("dragonsBlood"),
		QStringLiteral("playingWithFire"),
		QStringLiteral("armageddonsBlade"),
		QStringLiteral("hackAndSlash"),
		QStringLiteral("birthOfBarbarian"),
		QStringLiteral("newBeginning"),
		QStringLiteral("elixirOfLife"),
		QStringLiteral("riseOfTheNecromancer"),
		QStringLiteral("unholyAlliance"),
		QStringLiteral("spectreOfPower")
	};
	return regions.contains(entity);
}

bool isExpansionConfigEntity(
	const QString & relativePath,
	const QString & entity,
	const JsonNode & node,
	const ExpansionConfigContext & context
)
{
	const auto atOrAbove = [&node](int firstExpansionIndex)
	{
		const std::optional<int> index = indexedEntity(node);
		return index && *index >= firstExpansionIndex;
	};
	const QString path = relativePath.toLower();
	const auto startsWith = [&path](const QString & prefix)
	{
		return path == prefix || path.startsWith(prefix + QLatin1Char('/'));
	};

	if(startsWith(QStringLiteral("creatures")))
		return atOrAbove(context.roeFeatures.creaturesCount);
	if(startsWith(QStringLiteral("heroes")))
		return atOrAbove(context.roeFeatures.heroesCount);
	if(startsWith(QStringLiteral("heroclasses")))
		return atOrAbove(context.roeFeatures.factionsCount * 2);
	if(startsWith(QStringLiteral("artifacts")))
		return atOrAbove(context.roeFeatures.artifactsCount);
	if(startsWith(QStringLiteral("factions")))
		return atOrAbove(context.roeFeatures.factionsCount);
	if(startsWith(QStringLiteral("objects")))
		return atOrAbove(static_cast<int>(MapObjectBaseID::RANDOM_MONSTER_L5))
			|| containsEntityIdentifier(node, context.creatures);
	if(path == QStringLiteral("campaignsets.json"))
		return entity == QStringLiteral("ab") || entity == QStringLiteral("sod");
	if(path == QStringLiteral("campaignregions.json"))
		return isExpansionCampaignRegion(entity);
	return false;
}

void collectConfigResources(
	const JsonNode & node,
	HighResGeneration::EResourceCategory category,
	const QString & entity,
	const QString & relativePath,
	std::vector<std::string> keys,
	bool context,
	bool expansion,
	const ExpansionConfigContext & expansionContext,
	ResourceCategoryMap & result
)
{
	if(node.isStruct())
	{
		for(const auto & [key, child] : node.Struct())
		{
			const QString childEntity = keys.empty() ? QString::fromStdString(key) : entity;
			const bool childExpansion = expansion
				|| (keys.empty() && isExpansionConfigEntity(relativePath, childEntity, child, expansionContext));
			keys.push_back(key);
			collectConfigResources(
				child,
				refineConfigCategory(category, childEntity, keys),
				childEntity,
				relativePath,
				keys,
				context || isVisualGroupKey(key),
				childExpansion,
				expansionContext,
				result
			);
			keys.pop_back();
		}
	}
	else if(node.isVector())
	{
		for(const JsonNode & child : node.Vector())
			collectConfigResources(
				child,
				category,
				entity,
				relativePath,
				keys,
				context,
				expansion,
				expansionContext,
				result
			);
	}
	else if(node.isString() && !keys.empty())
	{
		const std::optional<EResType> type = visualResourceType(node.String(), keys.back(), context);
		if(type)
		{
			HighResGeneration::EResourceCategory resourceCategory = category;
			if(category == HighResGeneration::EResourceCategory::CREATURES
				&& normalizedConfigKey(keys.back()) == QStringLiteral("projectile"))
				resourceCategory = HighResGeneration::EResourceCategory::BATTLE;
			addResourceCategory(
				result,
				node.String(),
				*type,
				resourceCategory,
				expansion ? EContentOrigin::EXPANSION : EContentOrigin::BASE
			);
		}
	}
}

const ResourceCategoryMap & resourceCategoryMap()
{
	static const ResourceCategoryMap result = []()
	{
		ResourceCategoryMap categories;
		QStringList configDirectories = {QDir(QCoreApplication::applicationDirPath()).filePath("config")};
		for(const auto & dataPath : VCMIDirs::get().dataPaths())
			configDirectories.push_back(pathToQString(dataPath / "config"));
		configDirectories.removeDuplicates();

		ExpansionConfigContext expansionContext;
		expansionContext.roeFeatures = MapFormatFeaturesH3M::find(EMapFormat::ROE, 0);
		for(const QString & configDirectory : configDirectories)
		{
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
						if(index && *index >= expansionContext.roeFeatures.creaturesCount)
							expansionContext.creatures.insert(identifier);
					}
				}
				catch(const std::exception & exception)
				{
					logGlobal->warn(
						"HD mod generation: failed to read expansion creatures from %s: %s",
						file.fileName().toStdString(),
						exception.what()
					);
				}
			}
		}

		for(const QString & configDirectory : configDirectories)
		{
			if(!QDir(configDirectory).exists())
				continue;

			QDirIterator iterator(configDirectory, {"*.json"}, QDir::Files, QDirIterator::Subdirectories);
			while(iterator.hasNext())
			{
				const QString filePath = iterator.next();
				const QString relativePath = QDir(configDirectory).relativeFilePath(filePath);
				if(relativePath.startsWith(QStringLiteral("schemas/"))
					|| relativePath.startsWith(QStringLiteral("translations/")))
				{
					continue;
				}

				QFile file(filePath);
				if(!file.open(QIODevice::ReadOnly))
					continue;

				try
				{
					const QByteArray data = file.readAll();
					const JsonNode config(data.constData(), data.size(), relativePath.toStdString());
					collectConfigResources(
						config,
						categoryForConfigFile(relativePath),
						{},
						relativePath,
						{},
						false,
						false,
						expansionContext,
						categories
					);
				}
				catch(const std::exception & exception)
				{
					logGlobal->warn(
						"HD mod generation: failed to read resource categories from %s: %s",
						filePath.toStdString(),
						exception.what()
					);
				}
			}
		}

		const auto addAggregate = [&categories](const char * name, HighResGeneration::EResourceCategory category)
		{
			addResourceCategory(categories, name, EResType::ANIMATION, category, EContentOrigin::BASE);
		};
		addAggregate("ARTIFACT", HighResGeneration::EResourceCategory::ARTIFACTS);
		addAggregate("CPRSMALL", HighResGeneration::EResourceCategory::CREATURES);
		addAggregate("PORTRAITSLARGE", HighResGeneration::EResourceCategory::HERO_PORTRAITS);
		addAggregate("PORTRAITSSMALL", HighResGeneration::EResourceCategory::HERO_PORTRAITS);
		addAggregate("RESOURCE", HighResGeneration::EResourceCategory::RESOURCES);
		addAggregate("RESOUR82", HighResGeneration::EResourceCategory::RESOURCES);
		addAggregate("SECSK32", HighResGeneration::EResourceCategory::SKILLS);
		addAggregate("SECSKILL", HighResGeneration::EResourceCategory::SKILLS);
		addAggregate("SECSK82", HighResGeneration::EResourceCategory::SKILLS);
		addAggregate("SMALRES", HighResGeneration::EResourceCategory::RESOURCES);
		addAggregate("SPELLBON", HighResGeneration::EResourceCategory::SPELLS);
		addAggregate("SPELLINT", HighResGeneration::EResourceCategory::SPELLS);
		addAggregate("SPELLS", HighResGeneration::EResourceCategory::SPELLS);
		addAggregate("SPELTAB", HighResGeneration::EResourceCategory::INTERFACE_LEGACY);
		addAggregate("TWCRPORT", HighResGeneration::EResourceCategory::CREATURES);
		addAggregate("UN32", HighResGeneration::EResourceCategory::HERO_ICONS);
		addAggregate("UN44", HighResGeneration::EResourceCategory::HERO_ICONS);
		return categories;
	}();
	return result;
}
}
