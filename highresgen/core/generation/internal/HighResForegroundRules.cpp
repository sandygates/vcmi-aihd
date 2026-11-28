/*
 * HighResForegroundRules.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "HighResGenerationInternal.h"
#include "../../../../lib/VCMIDirs.h"
#include <algorithm>

namespace HighResGenerationInternal
{
const std::vector<HighResForegroundComposer::Rule> & configuredForegroundRules()
{
	static const std::vector<HighResForegroundComposer::Rule> rules = []
	{
		HighResForegroundComposer::Rule luckIcons;
		luckIcons.source = "SPRITES/ILCK82";
		luckIcons.targets = {
			"SPRITES/ILCK22",
			"SPRITES/ILCK30",
			"SPRITES/ILCK42",
			"SPRITES/ILCKB",
			"SPRITES/ILCKS",
		};
		luckIcons.sourceUpscaleFactor = 4;
		luckIcons.maskCloseRadius = 6;
		luckIcons.maskDilation = 1;
		luckIcons.maximumHolePixels = 64;
		luckIcons.completeCompactComponents = true;
		luckIcons.compactComponentDilation = 2;
		luckIcons.projectionCutout = true;

		HighResForegroundComposer::Rule moraleIcons;
		moraleIcons.source = "SPRITES/IMRL82";
		moraleIcons.targets = {
			"SPRITES/IMRL30",
			"SPRITES/IMRL42",
			"SPRITES/IMRLB",
		};
		moraleIcons.sourceUpscaleFactor = 4;
		moraleIcons.maskDilation = 2;
		moraleIcons.transparent = true;
		moraleIcons.transparentCutout.frameThresholds = {
			10.0,
			8.0,
			10.0,
			20.0,
			20.0,
			20.0,
			20.0,
		};
		moraleIcons.transparentCutout.exteriorBackgroundThresholds = {
			0.0,
			20.0,
			20.0,
			0.0,
			0.0,
			0.0,
			0.0,
		};
		moraleIcons.transparentCutout.trimUpperRightFrames = {1, 2};
		return std::vector<HighResForegroundComposer::Rule>{std::move(luckIcons), std::move(moraleIcons)};
	}();
	return rules;
}

const HighResForegroundComposer::Rule * configuredForegroundRule(const std::string & resource)
{
	const auto & rules = configuredForegroundRules();
	const auto result = std::find_if(
		rules.begin(),
		rules.end(),
		[&resource](const HighResForegroundComposer::Rule & rule)
		{
			return HighResForegroundComposer::isTarget(rule, resource);
		}
	);
	return result == rules.end() ? nullptr : &*result;
}

bool resourceNameLess(const std::string & lhs, const std::string & rhs)
{
	const int comparison = QString::fromStdString(lhs).compare(QString::fromStdString(rhs), Qt::CaseInsensitive);
	return comparison != 0 ? comparison < 0 : lhs < rhs;
}
}
