/*
 * HighResResourceCategories.cpp, part of VCMI engine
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
#include "HighResResourceCategoryRules.h"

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

using namespace HighResResourceCategoryRules;

namespace
{
HighResModGenerator::EResourceCategory categoryForResourceImpl(const ResourcePath & resource, bool semanticOnly)
{
	using EResourceCategory = HighResModGenerator::EResourceCategory;
	const size_t separator = resource.getName().find_last_of('/');
	const std::string leafName = resource.getName().substr(separator == std::string::npos ? 0 : separator + 1);
	const QString normalizedLeaf = QString::fromStdString(leafName);
	const QString upperLeaf = normalizedLeaf.toUpper();
	const QString upperStem = upperLeaf.section(QLatin1Char('.'), 0, 0);
	if(upperStem == QStringLiteral("SPELTAB"))
		return EResourceCategory::INTERFACE_LEGACY;
	if(upperStem == QStringLiteral("SPELLS") || upperStem == QStringLiteral("SPELLINT")
	   || upperStem == QStringLiteral("SPELLBON") || upperStem == QStringLiteral("SPELLSCR"))
		return EResourceCategory::SPELLS;

	// Terrain tiles are a fixed asset set. Do not infer additions from name suffixes.
	static const QSet<QString> terrainTileNames = {
		QStringLiteral("DIRTTL"), QStringLiteral("SANDTL"), QStringLiteral("GRASTL"), QStringLiteral("SNOWTL"),
		QStringLiteral("SWMPTL"), QStringLiteral("ROUGTL"), QStringLiteral("SUBBTL"), QStringLiteral("LAVATL"),
		QStringLiteral("WATRTL"), QStringLiteral("ROCKTL"), QStringLiteral("CLRRVR"), QStringLiteral("ICYRVR"),
		QStringLiteral("MUDRVR"), QStringLiteral("LAVRVR"), QStringLiteral("DIRTRD"), QStringLiteral("GRAVRD"),
		QStringLiteral("COBBRD"), QStringLiteral("CLRDELT1"), QStringLiteral("CLRDELT2"), QStringLiteral("CLRDELT3"),
		QStringLiteral("CLRDELT4"), QStringLiteral("ICEDELT1"), QStringLiteral("ICEDELT2"), QStringLiteral("ICEDELT3"),
		QStringLiteral("ICEDELT4"), QStringLiteral("MUDDELT1"), QStringLiteral("MUDDELT2"), QStringLiteral("MUDDELT3"),
		QStringLiteral("MUDDELT4"), QStringLiteral("LAVDELT1"), QStringLiteral("LAVDELT2"), QStringLiteral("LAVDELT3"),
		QStringLiteral("LAVDELT4"), QStringLiteral("EDG")
	};
	if(terrainTileNames.contains(upperStem))
		return EResourceCategory::TERRAIN_TILES;

	// These hard-coded families are either referenced by prefix or shared by unrelated config entities.
	if(upperStem.startsWith(QStringLiteral("HPL")))
		return EResourceCategory::HERO_PORTRAIT_LARGE;
	if(upperStem.startsWith(QStringLiteral("HPS")))
		return EResourceCategory::HERO_PORTRAIT_SMALL;
	if(upperStem.startsWith(QStringLiteral("PUZ")))
		return EResourceCategory::PUZZLE_MAPS;
	if(upperStem.startsWith(QStringLiteral("SP")) && upperStem.size() > 2 && upperStem[2].isDigit())
		return EResourceCategory::SPELL_EFFECTS;
	if(upperStem == QStringLiteral("SFZERK"))
		return EResourceCategory::SPELL_EFFECTS;
	if(upperStem.startsWith(QStringLiteral("SG")))
		return upperStem.endsWith(QStringLiteral("BACK"))
			? EResourceCategory::SIEGE_BACKGROUNDS
			: EResourceCategory::SIEGE_BATTLEFIELDS;
	if(upperStem.startsWith(QStringLiteral("TB")) && upperStem.endsWith(QStringLiteral("BACK")))
		return EResourceCategory::TOWN_BACKGROUNDS;
	if(resource.getName().starts_with("DATA/TPMAGE"))
		return EResourceCategory::MAGIC_SCHOOL;
	if(upperStem.startsWith(QStringLiteral("HALL")))
		return EResourceCategory::MAGIC_SCHOOL_BUILDING;
	if(upperStem.startsWith(QStringLiteral("TOWN")))
		return EResourceCategory::TOWN_INTERFACE;
	if(upperStem.startsWith(QStringLiteral("TO")) || upperStem.startsWith(QStringLiteral("TZ")))
		return EResourceCategory::TOWN_BUILDING_OVERLAYS;
	if(upperStem.startsWith(QStringLiteral("BLDG")) || upperStem.startsWith(QStringLiteral("TBRHOU")))
		return EResourceCategory::BUILDINGS;
	if(upperStem.startsWith(QStringLiteral("CBON")))
		return EResourceCategory::CAMPAIGN_SELECTION_ICONS;
	if(upperStem.startsWith(QStringLiteral("BO"))
	   && !upperStem.startsWith(QStringLiteral("BOX"))
	   && !upperStem.startsWith(QStringLiteral("BORES"))
	   && !upperStem.startsWith(QStringLiteral("BORD")))
		return EResourceCategory::CAMPAIGN_BONUS_ICONS;
	if(upperStem.startsWith(QStringLiteral("ABF")))
		return EResourceCategory::BOAT_FLAGS;
	if(upperStem.startsWith(QStringLiteral("AF")))
		return EResourceCategory::HERO_FLAGS;
	if(upperStem.startsWith(QStringLiteral("AVLAUTR")))
		return EResourceCategory::MAP_OBJECT_OBSTACLES;
	if(upperStem.startsWith(QStringLiteral("AVARTIF")))
		return EResourceCategory::ARTIFACT_IMAGES;
	if(upperStem.startsWith(QStringLiteral("AVA")) && upperStem.size() > 3 && upperStem[3].isDigit())
		return EResourceCategory::ADVENTURE_MAP_OBJECTS;
	if(upperStem.startsWith(QStringLiteral("GAMSELB"))
	   || upperStem.startsWith(QStringLiteral("MMENU"))
	   || upperStem.startsWith(QStringLiteral("GT"))
	   || upperStem.startsWith(QStringLiteral("CSS"))
	   || upperStem == QStringLiteral("MAINMENU")
	   || upperStem == QStringLiteral("NEWGAME")
	   || upperStem == QStringLiteral("LOADGAME")
	   || upperStem == QStringLiteral("MUMAP"))
		return EResourceCategory::MAIN_MENU;

	const ResourceCategoryMap & categories = resourceCategoryMap();
	const auto fullName = categories.find({resource.getName(), resource.getType()});
	if(fullName != categories.end())
		return categoryForUsage(fullName->second, semanticOnly);

	if(separator != std::string::npos)
	{
		const auto baseName = categories.find({resource.getName().substr(separator + 1), resource.getType()});
		if(baseName != categories.end())
			return categoryForUsage(baseName->second, semanticOnly);
	}

	const auto startsWithAny = [&upperLeaf](const QStringList & prefixes)
	{
		return std::any_of(
			prefixes.begin(),
			prefixes.end(),
			[&upperLeaf](const QString & prefix)
			{
				return upperLeaf.startsWith(prefix);
			}
		);
	};

	static const QStringList campaignRegionPrefixes = {
		QStringLiteral("G1"), QStringLiteral("G2"), QStringLiteral("G3"), QStringLiteral("E1"),
		QStringLiteral("E2"), QStringLiteral("N1"), QStringLiteral("S1"), QStringLiteral("BR"),
		QStringLiteral("IS"), QStringLiteral("KR"), QStringLiteral("NI"), QStringLiteral("TA"),
		QStringLiteral("AR"), QStringLiteral("HS"), QStringLiteral("BB"), QStringLiteral("NB"),
		QStringLiteral("EL"), QStringLiteral("RN"), QStringLiteral("UA"), QStringLiteral("SP")
	};
	static const QStringList expansionCampaignRegionPrefixes = {
		QStringLiteral("BR"), QStringLiteral("IS"), QStringLiteral("KR"), QStringLiteral("NI"),
		QStringLiteral("TA"), QStringLiteral("AR"), QStringLiteral("HS"), QStringLiteral("BB"),
		QStringLiteral("NB"), QStringLiteral("EL"), QStringLiteral("RN"), QStringLiteral("UA"),
		QStringLiteral("SP")
	};
	static const QSet<QString> campaignRegionColors = {
		QStringLiteral("COBL"), QStringLiteral("COBR"), QStringLiteral("COGR"), QStringLiteral("COOR"),
		QStringLiteral("COPI"), QStringLiteral("CORE"), QStringLiteral("COTE"), QStringLiteral("COVI"),
		QStringLiteral("ENBL"), QStringLiteral("ENBR"), QStringLiteral("ENGR"), QStringLiteral("ENOR"),
		QStringLiteral("ENPI"), QStringLiteral("ENRE"), QStringLiteral("ENTE"), QStringLiteral("ENVI"),
		QStringLiteral("SEBL"), QStringLiteral("SEBR"), QStringLiteral("SEGR"), QStringLiteral("SEOR"),
		QStringLiteral("SEPI"), QStringLiteral("SERE"), QStringLiteral("SETE"), QStringLiteral("SEVI")
	};
	const int suffixSeparator = upperStem.lastIndexOf('_');
	const QString regionSuffix = suffixSeparator >= 0 ? upperStem.mid(suffixSeparator + 1) : QString();
	const bool shortRegionSuffix = regionSuffix.startsWith(QStringLiteral("CO"))
		|| regionSuffix.startsWith(QStringLiteral("EN"))
		|| regionSuffix.startsWith(QStringLiteral("SE"));
	if(upperLeaf.startsWith(QStringLiteral("ARC_"))
		|| (suffixSeparator >= 0 && campaignRegionColors.contains(regionSuffix))
		|| (suffixSeparator >= 0 && startsWithAny(campaignRegionPrefixes)
			&& (regionSuffix == QStringLiteral("BG") || shortRegionSuffix)))
	{
		const bool expansion = startsWithAny(expansionCampaignRegionPrefixes);
		if(expansion && !semanticOnly)
			return EResourceCategory::EXPANSION;
		return regionSuffix == QStringLiteral("BG")
			? EResourceCategory::CAMPAIGN_MAP_BACKGROUNDS
			: EResourceCategory::CAMPAIGN_MAP_REGIONS;
	}
	if(startsWithAny({QStringLiteral("CB"), QStringLiteral("CAM"), QStringLiteral("CSL"), QStringLiteral("CSS")}))
		return EResourceCategory::CAMPAIGN_LEGACY;
	if(startsWithAny({QStringLiteral("AVADLIC"), QStringLiteral("AVAFLOT"), QStringLiteral("AVAWRE")}))
		return EResourceCategory::BOATS;
	if(upperLeaf.startsWith(QStringLiteral("AVASURV")))
		return EResourceCategory::MAP_OBJECTS_LEGACY;
	if(startsWithAny({QStringLiteral("AVG"), QStringLiteral("AVW")}))
		return EResourceCategory::CREATURES;
	if(upperLeaf.startsWith(QStringLiteral("AVC")))
		return EResourceCategory::TOWNS;
	if(startsWithAny({
		QStringLiteral("AVM"), QStringLiteral("AVX"), QStringLiteral("AVS"),
		QStringLiteral("AVT"), QStringLiteral("AVZ"), QStringLiteral("AVL"),
		QStringLiteral("AVR")
	}))
		return EResourceCategory::MAP_OBJECTS_LEGACY;
	if(startsWithAny({
		QStringLiteral("AV"), QStringLiteral("ABF"),
		QStringLiteral("ADAG"), QStringLiteral("ADCF"), QStringLiteral("ADVM")
	}))
		return EResourceCategory::ADVENTURE_LEGACY;
	if(upperLeaf.startsWith(QStringLiteral("OB")))
		return EResourceCategory::MAP_OBJECTS_LEGACY;
	static const QStringList interfaceLegacyPrefixes = {
		QStringLiteral("ADOP"), QStringLiteral("ADROLLVR"), QStringLiteral("ADSTAT"),
		QStringLiteral("ADVOPTS"), QStringLiteral("AISHIELD"), QStringLiteral("ALT"),
		QStringLiteral("APHL"), QStringLiteral("AOFL"), QStringLiteral("ARTIFBON"),
		QStringLiteral("ARROW"), QStringLiteral("AUIDAT"), QStringLiteral("AUIRES"),
		QStringLiteral("BOX"), QStringLiteral("CCELL"), QStringLiteral("CCRPOP"),
		QStringLiteral("CHAT"), QStringLiteral("CHRPOP"), QStringLiteral("CLR"),
		QStringLiteral("CODEFAUL"),
		QStringLiteral("CMB"), QStringLiteral("CMFL"), QStringLiteral("CMNUM"),
		QStringLiteral("COM"), QStringLiteral("CPRESULT"), QStringLiteral("CRDEFLT"),
		QStringLiteral("CROLL"),
		QStringLiteral("CREST"), QStringLiteral("CRSTKPU"), QStringLiteral("CRTOINFO"),
		QStringLiteral("DEFAULT"), QStringLiteral("DIALGBOX"), QStringLiteral("DIBOX"),
		QStringLiteral("FLAG"),
		QStringLiteral("GAMSE"), QStringLiteral("GARR"), QStringLiteral("GOLD"),
		QStringLiteral("GPUCRDIV"), QStringLiteral("GSEL"), QStringLiteral("GSP"),
		QStringLiteral("GSS"), QStringLiteral("GSTR"), QStringLiteral("GT"),
		QStringLiteral("HERO"), QStringLiteral("HIGH"),
		QStringLiteral("HISC"), QStringLiteral("HOUR"), QStringLiteral("HSBTN"),
		QStringLiteral("IBUY"), QStringLiteral("IBY"), QStringLiteral("IC"),
		QStringLiteral("IDV"), QStringLiteral("IGP"), QStringLiteral("IHM"),
		QStringLiteral("ILCK"), QStringLiteral("IMANA"), QStringLiteral("IMOBIL"),
		QStringLiteral("IMRL"), QStringLiteral("IOK"), QStringLiteral("IRC"),
		QStringLiteral("INTRO"), QStringLiteral("ISAVE"), QStringLiteral("ITG"),
		QStringLiteral("ITM"), QStringLiteral("ITP"), QStringLiteral("IVIEW"),
		QStringLiteral("KOV"), QStringLiteral("KRES"), QStringLiteral("KSTAT"),
		QStringLiteral("LOAD"),
		QStringLiteral("LVLUP"), QStringLiteral("MAINMENU"), QStringLiteral("MMENU"),
		QStringLiteral("MU"), QStringLiteral("NEWDAY"), QStringLiteral("NEWWEEK"),
		QStringLiteral("OV"), QStringLiteral("PR"), QStringLiteral("PSKIL"),
		QStringLiteral("QLEXIT"), QStringLiteral("QUEST"), QStringLiteral("RADAR"),
		QStringLiteral("RAN"), QStringLiteral("RECQ"), QStringLiteral("RECT"),
		QStringLiteral("SC"), QStringLiteral("SECSKILL"), QStringLiteral("SEL"),
		QStringLiteral("SKTRNBK"), QStringLiteral("SLID"), QStringLiteral("SPEL"),
		QStringLiteral("SPELLSCR"),
		QStringLiteral("SPLEV"), QStringLiteral("SSKILBON"), QStringLiteral("STATBAR"),
		QStringLiteral("SYS"), QStringLiteral("TP"), QStringLiteral("TRARR"),
		QStringLiteral("TRADE"), QStringLiteral("TRES"), QStringLiteral("TRRECB"),
		QStringLiteral("TSBTNS"), QStringLiteral("TSH"), QStringLiteral("TSRESOUR"),
		QStringLiteral("TSTAT"), QStringLiteral("UNGLDBAR"), QStringLiteral("UNIV"),
		QStringLiteral("VARBACK"), QStringLiteral("VWMAGALL")
	};
	if(startsWithAny(interfaceLegacyPrefixes))
		return EResourceCategory::INTERFACE_LEGACY;
	if(startsWithAny({
		QStringLiteral("GEMS"), QStringLiteral("LAVAM"), QStringLiteral("TBFRWTRW")
	}))
		return EResourceCategory::MAP_OBJECTS_LEGACY;
	if(upperLeaf.startsWith(QStringLiteral("CATAP"))
		|| (upperLeaf.size() >= 5 && upperLeaf.startsWith('C') && upperLeaf[1].isDigit()
			&& upperLeaf[2].isDigit() && upperLeaf.mid(3, 2) == QStringLiteral("SP"))
		|| startsWithAny({
			QStringLiteral("CMLMINE"), QStringLiteral("CMQSAND"), QStringLiteral("CSGRCK"),
			QStringLiteral("FLAME"), QStringLiteral("POOF"), QStringLiteral("BORES")
		}))
		return EResourceCategory::BATTLE_EFFECTS;
	if(resource.getType() == EResType::ANIMATION
		&& (normalizedLeaf.startsWith(QStringLiteral("AH")) || normalizedLeaf.startsWith(QStringLiteral("CH"))))
		return EResourceCategory::HERO_ANIMATIONS;
	return resource.getType() == EResType::ANIMATION
		? EResourceCategory::UNKNOWN_ANIMATIONS
		: EResourceCategory::UNKNOWN_IMAGES;
}

}

HighResModGenerator::EResourceCategory HighResModGenerator::categoryForResource(const ResourcePath & resource)
{
	return categoryForResourceImpl(resource, false);
}

HighResModGenerator::EResourceCategory HighResModGenerator::semanticCategoryForResource(const ResourcePath & resource)
{
	return categoryForResourceImpl(resource, true);
}

QString categoryKeyImpl(HighResModGenerator::EResourceCategory category)
{
	switch(category)
	{
		case HighResModGenerator::EResourceCategory::HERO_PORTRAITS:
			return QStringLiteral("heroPortraits");
		case HighResModGenerator::EResourceCategory::HERO_PORTRAIT_LARGE:
			return QStringLiteral("heroPortraitLarge");
		case HighResModGenerator::EResourceCategory::HERO_PORTRAIT_SMALL:
			return QStringLiteral("heroPortraitSmall");
		case HighResModGenerator::EResourceCategory::HERO_ICONS:
			return QStringLiteral("heroIcons");
		case HighResModGenerator::EResourceCategory::HERO_ANIMATIONS:
			return QStringLiteral("heroAnimations");
		case HighResModGenerator::EResourceCategory::HERO_FLAGS:
			return QStringLiteral("heroFlags");
		case HighResModGenerator::EResourceCategory::CREATURES:
			return QStringLiteral("creatures");
		case HighResModGenerator::EResourceCategory::TOWNS:
			return QStringLiteral("towns");
		case HighResModGenerator::EResourceCategory::BUILDINGS:
			return QStringLiteral("buildings");
		case HighResModGenerator::EResourceCategory::MINES:
			return QStringLiteral("mines");
		case HighResModGenerator::EResourceCategory::ARTIFACTS:
			return QStringLiteral("artifacts");
		case HighResModGenerator::EResourceCategory::ARTIFACT_IMAGES:
			return QStringLiteral("artifactImages");
		case HighResModGenerator::EResourceCategory::TERRAIN_TILES:
			return QStringLiteral("terrainTiles");
		case HighResModGenerator::EResourceCategory::TERRAIN:
			return QStringLiteral("terrain");
		case HighResModGenerator::EResourceCategory::INTERFACE:
			return QStringLiteral("interface");
		case HighResModGenerator::EResourceCategory::MAIN_MENU:
			return QStringLiteral("mainMenu");
		case HighResModGenerator::EResourceCategory::SPELLS:
			return QStringLiteral("spells");
		case HighResModGenerator::EResourceCategory::SPELL_EFFECTS:
			return QStringLiteral("spellEffects");
		case HighResModGenerator::EResourceCategory::SKILLS:
			return QStringLiteral("skills");
		case HighResModGenerator::EResourceCategory::BATTLE:
			return QStringLiteral("battle");
		case HighResModGenerator::EResourceCategory::BATTLEFIELDS:
			return QStringLiteral("battlefields");
		case HighResModGenerator::EResourceCategory::SIEGE_BATTLEFIELDS:
			return QStringLiteral("siegeBattlefields");
		case HighResModGenerator::EResourceCategory::SIEGE_BACKGROUNDS:
			return QStringLiteral("siegeBackgrounds");
		case HighResModGenerator::EResourceCategory::BOATS:
			return QStringLiteral("boats");
		case HighResModGenerator::EResourceCategory::BOAT_FLAGS:
			return QStringLiteral("boatFlags");
		case HighResModGenerator::EResourceCategory::CAMPAIGNS:
			return QStringLiteral("campaigns");
		case HighResModGenerator::EResourceCategory::DWELLINGS:
			return QStringLiteral("dwellings");
		case HighResModGenerator::EResourceCategory::MAP_OBJECTS:
			return QStringLiteral("mapObjects");
		case HighResModGenerator::EResourceCategory::RESOURCES:
			return QStringLiteral("resources");
		case HighResModGenerator::EResourceCategory::OTHER:
			return QStringLiteral("other");
		case HighResModGenerator::EResourceCategory::EXPANSION:
			return QStringLiteral("expansion");
		case HighResModGenerator::EResourceCategory::PUZZLE_MAPS:
			return QStringLiteral("puzzleMaps");
		case HighResModGenerator::EResourceCategory::CAMPAIGN_REGIONS:
			return QStringLiteral("campaignRegions");
		case HighResModGenerator::EResourceCategory::CAMPAIGN_MAP_BACKGROUNDS:
			return QStringLiteral("campaignMapBackgrounds");
		case HighResModGenerator::EResourceCategory::CAMPAIGN_MAP_REGIONS:
			return QStringLiteral("campaignMapRegions");
		case HighResModGenerator::EResourceCategory::CAMPAIGN_BONUS_ICONS:
			return QStringLiteral("campaignBonusIcons");
		case HighResModGenerator::EResourceCategory::CAMPAIGN_SELECTION_ICONS:
			return QStringLiteral("campaignSelectionIcons");
		case HighResModGenerator::EResourceCategory::CAMPAIGN_LEGACY:
			return QStringLiteral("campaignLegacy");
		case HighResModGenerator::EResourceCategory::ADVENTURE_LEGACY:
			return QStringLiteral("adventureLegacy");
		case HighResModGenerator::EResourceCategory::MAP_OBJECTS_LEGACY:
			return QStringLiteral("mapObjectsLegacy");
		case HighResModGenerator::EResourceCategory::ADVENTURE_MAP_OBJECTS:
			return QStringLiteral("adventureMapObjects");
		case HighResModGenerator::EResourceCategory::MAP_OBJECT_OBSTACLES:
			return QStringLiteral("mapObjectObstacles");
		case HighResModGenerator::EResourceCategory::TOWN_LEGACY:
			return QStringLiteral("townLegacy");
		case HighResModGenerator::EResourceCategory::TOWN_BACKGROUNDS:
			return QStringLiteral("townBackgrounds");
		case HighResModGenerator::EResourceCategory::TOWN_BUILDING_OVERLAYS:
			return QStringLiteral("townBuildingOverlays");
		case HighResModGenerator::EResourceCategory::MAGIC_SCHOOL_BUILDING:
			return QStringLiteral("magicSchoolBuilding");
		case HighResModGenerator::EResourceCategory::MAGIC_SCHOOL:
			return QStringLiteral("magicSchool");
		case HighResModGenerator::EResourceCategory::TOWN_INTERFACE:
			return QStringLiteral("townInterface");
		case HighResModGenerator::EResourceCategory::INTERFACE_LEGACY:
			return QStringLiteral("interfaceLegacy");
		case HighResModGenerator::EResourceCategory::TERRAIN_LEGACY:
			return QStringLiteral("terrainLegacy");
		case HighResModGenerator::EResourceCategory::BATTLE_EFFECTS:
			return QStringLiteral("battleEffects");
		case HighResModGenerator::EResourceCategory::UNKNOWN_IMAGES:
			return QStringLiteral("unknownImages");
		case HighResModGenerator::EResourceCategory::UNKNOWN_ANIMATIONS:
			return QStringLiteral("unknownAnimations");
		case HighResModGenerator::EResourceCategory::UNKNOWN:
			return QStringLiteral("unknown");
	}
	return {};
}

QString HighResModGenerator::categoryKey(EResourceCategory category)
{
	return categoryKeyImpl(category);
}
