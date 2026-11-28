/*
 * ImageSourceOverlay.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"
#include "ImageSourceOverlay.h"

#include "EFont.h"
#include "Colors.h"
#include "IFont.h"
#include "render/Canvas.h"
#include "render/IImage.h"
#include "render/IRenderHandler.h"
#include "render/IScreenHandler.h"

#include "../GameEngine.h"
#include "../../lib/CConfigHandler.h"
#include "../../lib/GameLibrary.h"
#include "../../lib/filesystem/Filesystem.h"
#include "../../lib/logging/CLogger.h"
#include "../../lib/modding/CModHandler.h"
#include "../../lib/modding/ModScope.h"
#include "../../lib/texts/CGeneralTextHandler.h"
#include "../../lib/texts/TextOperations.h"

namespace
{
bool wasEnabled = false;
ImageSourceRecords records;

std::string translate(const std::string & key, const std::string & fallback)
{
	std::string result = LIBRARY->generaltexth->translate(key);
	return result.empty() ? fallback : result;
}

std::string truncateText(const IFont & font, std::string text, int maxWidth)
{
	if (font.getStringWidth(text) <= maxWidth)
		return text;

	const std::string ellipsis = "...";
	while(!text.empty() && font.getStringWidth(ellipsis + text) > maxWidth)
		text.erase(0, TextOperations::getUnicodeCharacterSize(text.front()));

	return ellipsis + text;
}

std::string normalizeOrigin(std::string origin)
{
	static const std::array<std::string, 2> hdEditionPrefixes = {
		"hd-edition.",
		"hd-realesrgan."
	};

	for(const std::string & prefix : hdEditionPrefixes)
	{
		if(boost::algorithm::starts_with(origin, prefix))
		{
			origin.resize(prefix.size() - 1);
			break;
		}
	}

	return origin;
}

std::optional<std::pair<std::string, std::string>> resolveResource(const ResourcePath & candidate)
{
	if(!CResourceHandler::get()->existsResource(candidate))
		return std::nullopt;

	try
	{
		const std::string origin = normalizeOrigin(LIBRARY->modh->findResourceOrigin(candidate));
		if(origin == ModScope::scopeBuiltin())
			return std::pair{translate("vcmi.imageSourceOverlay.data", "data"), candidate.getOriginalName()};

		return std::pair{translate("vcmi.imageSourceOverlay.mod", "Mod") + ": " + origin, candidate.getOriginalName()};
	}
	catch(const std::exception & e)
	{
		logGlobal->debug("Image source overlay could not resolve provider for '%s': %s", candidate.getOriginalName(), e.what());
		return std::pair{translate("vcmi.imageSourceOverlay.unknown", "Unknown"), candidate.getOriginalName()};
	}
}

std::pair<std::string, std::string> resolveSource(const ResourcePath & source, int frame, int group)
{
	if(source.getType() == EResType::IMAGE)
	{
		const ImagePath image = ImagePath::fromResource(source);
		const int scalingFactor = ENGINE->screenHandler().getScalingFactor();

		if(settings["video"]["useHdTextures"].Bool() && scalingFactor > 1 && scalingFactor <= 4)
		{
			static const std::array<std::string, 5> scaledDataPath = {
				"", // 0x
				"DATA/",
				"DATA2X/",
				"DATA3X/",
				"DATA4X/",
			};
			static const std::array<std::string, 5> scaledSpritesPath = {
				"", // 0x
				"SPRITES/",
				"SPRITES2X/",
				"SPRITES3X/",
				"SPRITES4X/",
			};

			const ResourcePath scaledSprite(image.getName(), EResType::IMAGE);
			const ResourcePath scaledData(image.getName(), EResType::IMAGE);

			if(auto result = resolveResource(ImagePath::fromResource(scaledSprite).addPrefix(scaledSpritesPath.at(scalingFactor))))
				return *result;
			if(auto result = resolveResource(ImagePath::fromResource(scaledData).addPrefix(scaledDataPath.at(scalingFactor))))
				return *result;

			if(auto hdResource = ENGINE->renderHandler().findHdImageResource(image))
			{
				if(auto result = resolveResource(*hdResource))
					return {result->first, result->second + ":" + source.getOriginalName()};
			}
		}

		if(auto result = resolveResource(image.addPrefix("SPRITES/")))
			return *result;
		if(auto result = resolveResource(image.addPrefix("DATA/")))
			return *result;
	}
	else if(source.getType() == EResType::ANIMATION)
	{
		const int scalingFactor = ENGINE->screenHandler().getScalingFactor();
		if(settings["video"]["useHdTextures"].Bool() && scalingFactor > 1 && frame >= 0 && group >= 0)
		{
			if(auto hdResource = ENGINE->renderHandler().findHdAnimationResource(AnimationPath::fromResource(source), frame, group))
			{
				if(auto result = resolveResource(*hdResource))
					return {result->first, result->second + ":" + source.getOriginalName()};
			}
		}
	}

	if(auto result = resolveResource(source))
		return *result;

	return {translate("vcmi.imageSourceOverlay.generated", "Generated"), source.getOriginalName()};
}
}

bool ImageSourceOverlay::isEnabled()
{
	return ENGINE->isKeyboardCtrlDown();
}

bool ImageSourceOverlay::beginFrame()
{
	const bool active = isEnabled();
	const bool changed = active != wasEnabled;
	wasEnabled = active;
	records.clear();
	return changed;
}

void ImageSourceOverlay::registerSourcePath(const ResourcePath & source, const Rect & area, int frame, int group)
{
	if(!isEnabled() || source.empty())
		return;

	records.push_back({source, area, area, frame, group});
}

void ImageSourceOverlay::registerCanvasRegion(
	const ImageSourceRecords & sourceRecords,
	const Rect & sourceArea,
	const Rect & targetArea,
	int sourceScale,
	int targetScale)
{
	if(!isEnabled() || sourceRecords.empty())
		return;

	const Rect sourceLogicalArea(sourceArea.topLeft() / sourceScale, sourceArea.dimensions() / sourceScale);
	const Rect targetLogicalArea(targetArea.topLeft() / targetScale, targetArea.dimensions() / targetScale);
	const Point sourceSize = sourceLogicalArea.dimensions();

	if(sourceSize.x <= 0 || sourceSize.y <= 0)
		return;

	for(const ImageSourceRecord & record : sourceRecords)
	{
		if(!record.area.intersectionTest(sourceLogicalArea))
			continue;

		const Rect clipped = record.area.intersect(sourceLogicalArea);
		const Point relativePosition = clipped.topLeft() - sourceLogicalArea.topLeft();
		const Point relativeSize = clipped.dimensions();
		const Point scaledPosition = relativePosition * targetLogicalArea.dimensions() / sourceSize;
		const Point scaledSize = relativeSize * targetLogicalArea.dimensions() / sourceSize;

		if(scaledSize.x <= 0 || scaledSize.y <= 0)
			continue;

		const Rect targetRecordArea(targetLogicalArea.topLeft() + scaledPosition, scaledSize);
		records.push_back({record.source, targetRecordArea, targetLogicalArea, record.frame, record.group});
	}
}

void ImageSourceOverlay::draw(Canvas & canvas)
{
	if(!isEnabled())
		return;

	const Point cursor = ENGINE->getCursorPosition();
	const ImageSourceRecord * hovered = nullptr;

	for(auto it = records.rbegin(); it != records.rend(); ++it)
	{
		const ImageSourceRecord & record = *it;
		if(record.area.isInside(cursor))
		{
			hovered = &record;
			break;
		}
	}

	if(!hovered)
		return;

	const auto [provider, sourcePath] = resolveSource(hovered->source, hovered->frame, hovered->group);
	const auto font = ENGINE->renderHandler().loadFont(EFonts::FONT_SMALL);
	const Point screen = ENGINE->screenDimensions();
	const int padding = 4;
	const int maxTextWidth = std::max(20, screen.x - 32);
	const int lineHeight = font->getLineHeight();

	const std::string providerText = truncateText(*font, provider, maxTextWidth);
	const std::string fileText = truncateText(
		*font,
		translate("vcmi.imageSourceOverlay.file", "File") + ": " + sourcePath,
		maxTextWidth);

	const int textWidth = std::max(font->getStringWidth(providerText), font->getStringWidth(fileText));
	const Point boxSize(textWidth + padding * 2, lineHeight * 2 + padding * 2);

	Point boxPos = cursor + Point(14, 18);
	boxPos.x = std::clamp(boxPos.x, padding, std::max(padding, screen.x - boxSize.x - padding));
	boxPos.y = std::clamp(boxPos.y, padding, std::max(padding, screen.y - boxSize.y - padding));

	const Rect box(boxPos, boxSize);

	canvas.drawBorder(hovered->area, Colors::BRIGHT_YELLOW);
	canvas.drawColor(box, Colors::BLACK);
	canvas.drawBorder(box, Colors::BRIGHT_YELLOW);
	canvas.drawText(boxPos + Point(padding, padding), EFonts::FONT_SMALL, Colors::WHITE, ETextAlignment::TOPLEFT, providerText);
	canvas.drawText(boxPos + Point(padding, padding + lineHeight), EFonts::FONT_SMALL, Colors::WHITE, ETextAlignment::TOPLEFT, fileText);
}
