/*
 * HighResInterfacePreparation.cpp, part of VCMI engine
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

namespace
{
QString interfaceResourceKey(const std::string & name)
{
	QString result = QString::fromStdString(name);
	result = result.section(QLatin1Char('/'), -1);
	result = result.section(QLatin1Char('.'), 0, 0);
	return result.toUpper();
}
}

void HighResModGenerator::loadInterfaceKeyingReferences()
{
	interfaceKeyingBackground = {};
	interfaceKeyingPlacements.clear();

	try
	{
		const JsonNode config(JsonPath::builtin("config/mainmenu.json"));
		const JsonNode & window = config["window"];
		const JsonNode & backgroundConfig = window["background"];

		QString backgroundName;
		if(backgroundConfig.isString())
			backgroundName = QString::fromStdString(backgroundConfig.String());
		else if(backgroundConfig.isVector() && !backgroundConfig.Vector().empty())
			backgroundName = QString::fromStdString(backgroundConfig.Vector().front().String());

		if(backgroundName.isEmpty())
			return;

		const ISimpleResourceLoader * loader = CResourceHandler::get(ModScope::scopeBuiltin());
		if(!loader)
		{
			logGlobal->warn("HD mod generation: builtin resource filesystem is unavailable for main-menu keying");
			return;
		}

		const QString backgroundKey = interfaceResourceKey(backgroundName.toStdString());
		const ImagePath exactBackgroundPath = ImagePath::builtin(backgroundName.toStdString());
		std::optional<ResourcePath> backgroundPath;
		if(loader->existsResource(exactBackgroundPath))
			backgroundPath = exactBackgroundPath;
		else
		{
			const auto candidates = loader->getFilteredFiles([&backgroundKey](const ResourcePath & resource)
			{
				return resource.getType() == EResType::IMAGE && interfaceResourceKey(resource.getName()) == backgroundKey;
			});
			if(!candidates.empty())
				backgroundPath = *candidates.begin();
		}
		if(!backgroundPath)
		{
			logGlobal->warn(
				"HD mod generation: failed to locate main-menu keying background %s",
				backgroundName.toStdString()
			);
			return;
		}

		const auto data = loader->load(*backgroundPath)->readAll();
		QImage background;
		if(!decodeImage(QByteArray(reinterpret_cast<const char *>(data.first.get()), static_cast<int>(data.second)), background))
		{
			logGlobal->warn(
				"HD mod generation: failed to decode main-menu keying background %s",
				backgroundName.toStdString()
			);
			return;
		}

		interfaceKeyingBackground = background.convertToFormat(QImage::Format_RGBA8888);
		const auto addPlacement = [this](const JsonNode & node, const JsonNode & name, bool centered)
		{
			if(!name.isString())
				return;

			const QString key = interfaceResourceKey(name.String());
			if(key.isEmpty() || interfaceKeyingPlacements.contains(key))
				return;

			InterfaceKeyingPlacement placement;
			placement.position = QPoint(
				static_cast<int>(node["x"].Integer()),
				static_cast<int>(node["y"].Integer())
			);
			placement.centered = centered;
			interfaceKeyingPlacements.insert(key, placement);
		};
		const auto addPlacements = [&addPlacement](const JsonNode & node, bool centered)
		{
			const JsonNode & names = node["name"];
			if(names.isString())
				addPlacement(node, names, centered);
			else if(names.isVector())
			{
				for(const JsonNode & name : names.Vector())
					addPlacement(node, name, centered);
			}
		};

		for(const JsonNode & item : window["items"].Vector())
		{
			for(const JsonNode & button : item["buttons"].Vector())
				addPlacements(button, button["center"].Bool());
			for(const JsonNode & image : item["images"].Vector())
				addPlacements(image, false);
		}
		logGlobal->info(
			"HD mod generation: loaded main-menu keying background %s (%dx%d) with %d placements",
			backgroundName.toStdString(),
			interfaceKeyingBackground.width(),
			interfaceKeyingBackground.height(),
			static_cast<int>(interfaceKeyingPlacements.size())
		);
	}
	catch(const std::exception & exception)
	{
		logGlobal->warn("HD mod generation: failed to load main-menu keying references: %s", exception.what());
		interfaceKeyingBackground = {};
		interfaceKeyingPlacements.clear();
	}
}

QImage HighResModGenerator::interfaceBackgroundReference(
	const PreparedImage & prepared,
	const QImage & source
) const
{
	if(interfaceKeyingBackground.isNull() || source.isNull())
		return {};

	const QString name = QString::fromStdString(
		prepared.type == PreparedImage::EType::ANIMATION_FRAME
			? prepared.animation.getName()
			: prepared.resource.getName()
	);
	const QString key = interfaceResourceKey(name.toStdString());
	auto placement = interfaceKeyingPlacements.constFind(key);
	if(placement == interfaceKeyingPlacements.constEnd() && prepared.type == PreparedImage::EType::ANIMATION_FRAME)
	{
		const QString resourceKey = interfaceResourceKey(prepared.resource.getName());
		placement = interfaceKeyingPlacements.constFind(resourceKey);
	}
	if(placement == interfaceKeyingPlacements.constEnd())
		return {};

	QPoint topLeft = placement->position;
	if(placement->centered)
		topLeft -= QPoint(source.width() / 2, source.height() / 2);

	const QRect sourceRect(topLeft, source.size());
	if(!QRect(QPoint(), interfaceKeyingBackground.size()).contains(sourceRect))
		return {};

	return interfaceKeyingBackground.copy(sourceRect).convertToFormat(QImage::Format_RGBA8888);
}

void HighResModGenerator::prepareMenuBackgroundContext(PreparedImage & prepared, QImage & source) const
{
	if(prepared.type != PreparedImage::EType::STATIC_IMAGE
		|| interfaceResourceKey(prepared.resource.getName()) != QStringLiteral("MAINMENU")
		|| interfaceKeyingBackground.isNull())
		return;

	const QImage menuSource = source.convertToFormat(QImage::Format_RGBA8888);
	if(menuSource.isNull() || menuSource.width() > interfaceKeyingBackground.width()
		|| menuSource.height() > interfaceKeyingBackground.height())
		return;

	const QRect cropRect(
		interfaceKeyingBackground.width() - menuSource.width(),
		(interfaceKeyingBackground.height() - menuSource.height()) / 2,
		menuSource.width(),
		menuSource.height()
	);
	const QImage backgroundCrop = interfaceKeyingBackground.copy(cropRect).convertToFormat(QImage::Format_RGBA8888);
	if(backgroundCrop != menuSource)
		return;

	source = interfaceKeyingBackground;
	prepared.preparationCrop = cropRect;
}

bool HighResModGenerator::applyHeroInfoSkillIconsHighResolution(
	QImage & image,
	const PreparedImage & prepared,
	int scale
) const
{
	if(prepared.type != PreparedImage::EType::STATIC_IMAGE
		|| prepared.resource.getName() != "DATA/ADSTATHR"
		|| image.size() != QSize(176 * scale, 166 * scale))
	{
		return false;
	}

	const QString contentRoot = QDir(finalModDir).filePath(QStringLiteral("content"));
	std::vector<std::pair<QString, std::vector<QImage>>> candidates;
	candidates.emplace_back(
		QDir(contentRoot).filePath(QStringLiteral("SPRITES%1X/PSKILL").arg(scale)),
		std::vector<QImage>()
	);
	if(scale != 2)
	{
		candidates.emplace_back(
			QDir(contentRoot).filePath(QStringLiteral("SPRITES2X/PSKILL")),
			std::vector<QImage>()
		);
	}

	for(auto & [directoryPath, frames] : candidates)
	{
		const QDir directory(directoryPath);
		bool complete = true;
		for(int frame = 0; frame < 6; ++frame)
		{
			const QImage imageFile(
				directory.filePath(QStringLiteral("000_0000%1.PNG").arg(frame))
			);
			if(imageFile.isNull())
			{
				complete = false;
				break;
			}
			frames.push_back(imageFile);
		}
		if(complete)
		{
			QImage replacement;
			if(HeroInfoSkillIcons::replaceIconsAtScale(image, frames, scale, replacement))
			{
				image = std::move(replacement);
				return true;
			}
		}
	}
	return false;
}

QImage HighResModGenerator::cropPreparedContext(const PreparedImage & prepared, const QImage & image) const
{
	if(!prepared.preparationCrop.isValid() || !prepared.sourceSize.isValid() || image.isNull())
		return image;

	const int factorX = image.width() / prepared.sourceSize.width();
	const int factorY = image.height() / prepared.sourceSize.height();
	if(factorX <= 0 || factorY <= 0)
		return image;

	const QRect cropRect(
		prepared.preparationCrop.x() * factorX,
		prepared.preparationCrop.y() * factorY,
		prepared.preparationCrop.width() * factorX,
		prepared.preparationCrop.height() * factorY
	);
	return image.rect().contains(cropRect) ? image.copy(cropRect) : image;
}
