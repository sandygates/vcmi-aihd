/*
 * HighResGenerationPaths.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "../internal/HighResGenerationCommon.h"

using namespace HighResGenerationInternal;

bool HighResModGenerator::largerAnimationSource(
	const ResourcePath & resource,
	ResourcePath & source
)
{
	if(resource.getType() != EResType::ANIMATION)
		return false;

	// The larger atlas supplies image content; the target atlas still supplies frame layout.
	const std::string & name = resource.getName();
	if(const HighResForegroundComposer::Rule * rule = configuredForegroundRule(name))
	{
		source = ResourcePath(rule->source, EResType::ANIMATION);
		return true;
	}
	if(const AdventureFrameMappingConfig * mapping = adventureFrameMapping(resource))
	{
		source = mapping->source;
		return true;
	}
	if(const std::optional<ResourcePath> combatAnimation = adventureAnimationSource(resource))
	{
		source = *combatAnimation;
		return true;
	}
	if(name == "SPRITES/PSKIL32" || name == "SPRITES/PSKIL42")
	{
		// PSKIL42 artwork for knowledge and spell points is swapped relative to PSKILL.
		source = ResourcePath("SPRITES/PSKILL", EResType::ANIMATION);
		return true;
	}
	if(name == "SPRITES/SECSK32")
	{
		source = ResourcePath("SPRITES/SECSK82", EResType::ANIMATION);
		return true;
	}
	if(name == "SPRITES/SECSKILL")
	{
		source = ResourcePath("SPRITES/SECSK82", EResType::ANIMATION);
		return true;
	}
	if(name == "SPRITES/UN32")
	{
		if(!unSpecialtyFrameMappings().frames.empty())
			return false;
		source = ResourcePath("SPRITES/UN44", EResType::ANIMATION);
		return true;
	}
	if(name == "SPRITES/CPRSMALL")
	{
		source = ResourcePath("SPRITES/TWCRPORT", EResType::ANIMATION);
		return true;
	}
	if(name == "SPRITES/RESOURCE" || name == "SPRITES/SMALRES")
	{
		source = ResourcePath("SPRITES/RESOUR82", EResType::ANIMATION);
		return true;
	}
	if(name == "SPRITES/SPELLINT")
	{
		source = ResourcePath("SPRITES/SPELLSCR", EResType::ANIMATION);
		return true;
	}
	return false;
}

QString HighResModGenerator::scaledResourcePath(const ResourcePath & resource, int scale)
{
	const QString name = QString::fromStdString(resource.getName());
	if(name.startsWith("DATA/"))
		return QStringLiteral("DATA%1X/%2").arg(scale).arg(name.mid(5));
	if(name.startsWith("SPRITES/"))
		return QStringLiteral("SPRITES%1X/%2").arg(scale).arg(name.mid(8));
	return {};
}

QString HighResModGenerator::animationBaseName(const AnimationPath & resource)
{
	QString name = QString::fromStdString(resource.getName());
	if(name.startsWith(QStringLiteral("SPRITES/")))
		name.remove(0, QStringLiteral("SPRITES/").size());
	return name;
}

QString HighResModGenerator::animationFrameFileName(size_t group, size_t frame)
{
	return QStringLiteral("%1_%2.PNG").arg(group, 3, 10, QChar('0')).arg(frame, 5, 10, QChar('0'));
}

QString HighResModGenerator::scaledAnimationDirectory(const AnimationPath & resource, int scale)
{
	return QStringLiteral("SPRITES%1X/%2").arg(scale).arg(animationBaseName(resource));
}
