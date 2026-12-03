/*
 * HighResMappingModel.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "../StdInc.h"

#include "HighResMappingModel.h"

#include "../../core/generation/HighResModGenerator.h"
#include "../../../lib/VCMIDirs.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>

#include <algorithm>
#include <map>
#include <set>

namespace
{
QString configFilePath(const QString & fileName)
{
	QStringList directories{
		QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("config"))
	};
	for(const auto & path : VCMIDirs::get().dataPaths())
		directories.push_back(QString::fromStdWString((path / "config").wstring()));
	directories.removeDuplicates();

	for(const QString & directory : directories)
	{
		const QString path = QDir(directory).filePath(fileName);
		if(QFileInfo(path).isFile())
			return path;
	}
	return {};
}

bool readJsonObject(
	const QString & path,
	QJsonObject & object,
	QString & error
)
{
	QFile file(path);
	if(!file.open(QIODevice::ReadOnly))
	{
		error = QObject::tr("Failed to open mapping configuration: %1").arg(path);
		return false;
	}
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		error = QObject::tr("Invalid mapping configuration %1: %2")
					.arg(path, parseError.errorString());
		return false;
	}
	object = document.object();
	return true;
}

HighResMvp::ManifestMappingOperation flipOperation(bool horizontal)
{
	HighResMvp::ManifestMappingOperation operation;
	operation.type = "flip";
	operation.horizontal = horizontal;
	return operation;
}

std::string metadataJson(const QJsonObject & object)
{
	return QJsonDocument(object)
		.toJson(QJsonDocument::Compact)
		.toStdString();
}

QString resourceName(const QJsonValue & value)
{
	return value.toString().trimmed();
}

HighResUi::HighResMappingSource animationSource(
	const QString & name,
	const std::string & role,
	std::optional<size_t> group,
	std::optional<size_t> frame
)
{
	HighResUi::HighResMappingSource source;
	source.resource = ResourcePath(name.toStdString(), EResType::ANIMATION);
	source.type = HighResMvp::ManifestInputType::ANIMATION;
	source.role = role;
	source.groupIndex = group;
	source.frameIndex = frame;
	return source;
}

std::vector<HighResMvp::ManifestMappingContour> mappingContours(
	const QJsonArray & paths
)
{
	std::vector<HighResMvp::ManifestMappingContour> result;
	for(const QJsonValue & pathValue : paths)
	{
		const QJsonObject path = pathValue.toObject();
		HighResMvp::ManifestMappingContour contour;
		contour.include = path.value(QStringLiteral("include")).toBool(true);
		for(const QJsonValue & pointValue :
			path.value(QStringLiteral("points")).toArray())
		{
			const QJsonArray point = pointValue.toArray();
			if(point.size() != 2
				|| !point.at(0).isDouble()
				|| !point.at(1).isDouble())
				continue;
			contour.points.push_back({
				point.at(0).toDouble(),
				point.at(1).toDouble(),
			});
		}
		if(contour.points.size() >= 3)
			result.push_back(std::move(contour));
	}
	return result;
}
}

namespace HighResUi
{
bool HighResMappingModel::load(QString & error)
{
	mappingGroups.clear();
	if(!loadAdventureMappings(error))
		return false;
	if(!loadSpecialtyMappings(error))
		return false;
	if(!loadCutoutBoundaries(error))
		return false;
	loadSelection();
	return true;
}

const std::vector<HighResMappingGroup> & HighResMappingModel::groups() const
{
	return mappingGroups;
}

QSet<QString> HighResMappingModel::selectedGroupIds() const
{
	QSet<QString> result;
	for(const HighResMappingGroup & group : mappingGroups)
	{
		if(group.selectable && group.selected)
			result.insert(group.id);
	}
	return result;
}

void HighResMappingModel::setSelectedGroupIds(const QSet<QString> & selected)
{
	for(HighResMappingGroup & group : mappingGroups)
		group.selected = group.selectable && selected.contains(group.id);
}

void HighResMappingModel::saveSelection() const
{
	QSettings settings(QStringLiteral("VCMI"), QStringLiteral("HighResGenerator"));
	QStringList selected;
	for(const HighResMappingGroup & group : mappingGroups)
	{
		if(group.selectable && group.selected)
			selected.push_back(group.id);
	}
	settings.setValue(QStringLiteral("selectedMappings"), selected);
}

std::vector<HighResMappingDefinition>
HighResMappingModel::selectedMappingsForResources(
	const std::vector<ResourcePath> & resources
) const
{
	const std::set<ResourcePath> selectedResources(
		resources.begin(),
		resources.end()
	);
	std::vector<HighResMappingDefinition> result;
	for(const HighResMappingGroup & group : mappingGroups)
	{
		if(!group.selectable || !group.selected)
			continue;
		for(const HighResMappingDefinition & definition : group.mappings)
		{
			if(selectedResources.contains(definition.target))
				result.push_back(definition);
		}
	}
	return result;
}

size_t HighResMappingModel::selectedRuleCountForResources(
	const std::vector<ResourcePath> & resources
) const
{
	return selectedMappingsForResources(resources).size();
}

size_t HighResMappingModel::selectedGroupCount() const
{
	size_t result = 0;
	for(const HighResMappingGroup & group : mappingGroups)
	{
		if(group.selectable && group.selected)
			++result;
	}
	return result;
}

size_t HighResMappingModel::selectedGroupCountForResources(
	const std::vector<ResourcePath> & resources
) const
{
	const std::set<ResourcePath> selectedResources(
		resources.begin(),
		resources.end()
	);
	size_t result = 0;
	for(const HighResMappingGroup & group : mappingGroups)
	{
		if(!group.selectable || !group.selected)
			continue;
		const auto mapping = std::find_if(
			group.mappings.begin(),
			group.mappings.end(),
			[&selectedResources](const HighResMappingDefinition & definition)
			{
				return selectedResources.contains(definition.target);
			}
		);
		if(mapping != group.mappings.end())
			++result;
	}
	return result;
}

bool HighResMappingModel::loadAdventureMappings(QString & error)
{
	const QString path = configFilePath(
		QStringLiteral("highres-adventure-frame-mappings.json")
	);
	if(path.isEmpty())
	{
		error = QObject::tr("Adventure frame mapping configuration was not found.");
		return false;
	}

	QJsonObject root;
	if(!readJsonObject(path, root, error))
		return false;
	const QJsonArray resources = root.value(QStringLiteral("resources")).toArray();
	if(resources.isEmpty())
	{
		error = QObject::tr("Adventure frame mapping configuration has no resources.");
		return false;
	}

	for(const QJsonValue & value : resources)
	{
		const QJsonObject resource = value.toObject();
		const QString targetName = resourceName(resource.value(QStringLiteral("mapAnimation")));
		const QString sourceName = resourceName(resource.value(QStringLiteral("combatAnimation")));
		if(targetName.isEmpty() || sourceName.isEmpty())
			continue;

		const bool horizontalFlip = resource.value(QStringLiteral("horizontalFlip")).toBool(false);
		HighResMappingGroup group;
		group.id = QStringLiteral("adventure:") + targetName;
		group.category = QObject::tr("Adventure frame mappings");
		group.title = resource.value(QStringLiteral("creature")).toString();
		if(group.title.isEmpty())
			group.title = targetName;
		group.target = targetName;
		group.source = sourceName;

		HighResModGenerator::ResourceInfo targetInfo;
		const bool targetInspected =
			HighResModGenerator::inspectResource(
				ResourcePath(targetName.toStdString(), EResType::ANIMATION),
				targetInfo
			)
			&& targetInfo.dimensions.isValid();

		std::set<int> mappedTargetFrames;
		for(const QJsonValue & mappingValue : resource.value(QStringLiteral("mappings")).toArray())
		{
			const QJsonObject legacy = mappingValue.toObject();
			const QJsonObject source = legacy.value(QStringLiteral("source")).toObject();
			if(source.isEmpty())
				continue;
			const int sourceGroup = source.value(QStringLiteral("group")).toInt(-1);
			const int sourceFrame = source.value(QStringLiteral("frame")).toInt(-1);
			if(sourceGroup < 0 || sourceFrame < 0)
				continue;

			std::set<int> targetFrames;
			for(const QJsonValue & frame : legacy.value(QStringLiteral("duplicateMapFrames")).toArray())
				targetFrames.insert(frame.toInt(-1));
			targetFrames.insert(legacy.value(QStringLiteral("mapFrame")).toInt(-1));

			for(const int targetFrame : targetFrames)
			{
				if(targetFrame < 0 || !mappedTargetFrames.insert(targetFrame).second)
					continue;

				HighResMappingDefinition definition;
				definition.id = QStringLiteral("adventure:%1:%2")
									.arg(targetName)
									.arg(targetFrame);
				definition.groupId = group.id;
				definition.target = ResourcePath(
					targetName.toStdString(),
					EResType::ANIMATION
				);
				definition.sources.push_back(animationSource(
					sourceName,
					"base",
					static_cast<size_t>(sourceGroup),
					static_cast<size_t>(sourceFrame)
				));
				definition.mapping.generic = true;
				definition.mapping.enabled = true;
				definition.mapping.id = definition.id.toStdString();
				definition.mapping.mode = "replace";
				definition.mapping.scope = "frame";
				definition.mapping.target.resourceId = targetName.toStdString();
				definition.mapping.target.kind = "animation";
				definition.mapping.target.groupIndex = 0;
				definition.mapping.target.frameIndex = static_cast<size_t>(targetFrame);
				HighResMvp::ManifestMappingOperation trim;
				trim.type = "trim";
				trim.input = "base";
				trim.threshold = 16;
				definition.mapping.operations.push_back(std::move(trim));
				if(horizontalFlip)
				{
					definition.mapping.operations.push_back(
						flipOperation(true)
					);
				}
				if(targetInspected)
				{
					HighResMvp::ManifestMappingOperation fit;
					fit.type = "fit";
					fit.input = "base";
					fit.fit = "contain";
					fit.width = targetInfo.dimensions.width();
					fit.height = targetInfo.dimensions.height();
					definition.mapping.operations.push_back(std::move(fit));
				}
				definition.mapping.metadataJson = metadataJson(QJsonObject{
					{"mappingType", "adventure-frame"},
					{"creature", resource.value(QStringLiteral("creature"))},
					{"creatureId", resource.value(QStringLiteral("creatureId"))},
					{"targetResource", targetName},
					{"sourceResource", sourceName},
					{"targetFrame", targetFrame},
					{"sourceGroup", sourceGroup},
					{"sourceFrame", sourceFrame},
					{"horizontalFlip", horizontalFlip},
				});
				group.mappings.push_back(std::move(definition));
			}
		}
		group.ruleCount = group.mappings.size();
		if(group.ruleCount > 0)
			mappingGroups.push_back(std::move(group));
	}
	return true;
}

bool HighResMappingModel::loadSpecialtyMappings(QString & error)
{
	const QString path = configFilePath(
		QStringLiteral("highres-un-specialty-frame-mappings.json")
	);
	if(path.isEmpty())
	{
		error = QObject::tr("Specialty frame mapping configuration was not found.");
		return false;
	}

	QJsonObject root;
	if(!readJsonObject(path, root, error))
		return false;
	const QJsonObject background = root.value(QStringLiteral("background")).toObject();
	const QString backgroundName = resourceName(background.value(QStringLiteral("animation")));
	const QJsonArray frames = root.value(QStringLiteral("frames")).toArray();
	if(backgroundName.isEmpty() || frames.isEmpty())
		return true;
	const int backgroundGroup = background.value(QStringLiteral("group")).toInt(0);
	const int backgroundFrame = background.value(QStringLiteral("frame")).toInt(0);
	QImage backgroundSource;
	HighResModGenerator::ResourceInfo backgroundInfo;
	if(!HighResModGenerator::loadResourceFrame(
		ResourcePath(backgroundName.toStdString(), EResType::ANIMATION),
		static_cast<size_t>(backgroundGroup),
		static_cast<size_t>(backgroundFrame),
		backgroundSource,
		backgroundInfo
	) || backgroundSource.isNull())
	{
		error = QObject::tr("Could not load specialty background %1.")
					.arg(backgroundName);
		return false;
	}

	for(const QString & targetName :
		{QStringLiteral("SPRITES/UN32"), QStringLiteral("SPRITES/UN44")})
	{
		HighResMappingGroup group;
		group.id = QStringLiteral("specialty:") + targetName;
		group.category = QObject::tr("Specialty composition mappings");
		group.title = targetName;
		group.target = targetName;
		group.source = backgroundName;

		std::set<int> mappedTargetFrames;
		for(const QJsonValue & frameValue : frames)
		{
			const QJsonObject source = frameValue.toObject();
			const int targetFrame = source.value(QStringLiteral("frame")).toInt(-1);
			const QString sourceName = resourceName(source.value(QStringLiteral("animation")));
			const int sourceGroup = source.value(QStringLiteral("group")).toInt(-1);
			const int sourceFrame = source.value(QStringLiteral("sourceFrame")).toInt(-1);
			if(targetFrame < 0 || sourceName.isEmpty()
				|| sourceGroup < 0 || sourceFrame < 0
				|| !mappedTargetFrames.insert(targetFrame).second)
				continue;

			HighResMappingDefinition definition;
			definition.id = QStringLiteral("specialty:%1:%2")
								.arg(targetName)
								.arg(targetFrame);
			definition.groupId = group.id;
			definition.target = ResourcePath(
				targetName.toStdString(),
				EResType::ANIMATION
			);
			definition.sources.push_back(animationSource(
				backgroundName,
				"background",
				static_cast<size_t>(backgroundGroup),
				static_cast<size_t>(backgroundFrame)
			));
			definition.sources.push_back(animationSource(
				sourceName,
				"foreground",
				static_cast<size_t>(sourceGroup),
				static_cast<size_t>(sourceFrame)
			));
			definition.mapping.generic = true;
			definition.mapping.enabled = true;
			definition.mapping.id = definition.id.toStdString();
			definition.mapping.mode = "compose";
			definition.mapping.scope = "frame";
			definition.mapping.target.resourceId = targetName.toStdString();
			definition.mapping.target.kind = "animation";
			definition.mapping.target.groupIndex = 0;
			definition.mapping.target.frameIndex = static_cast<size_t>(targetFrame);
			definition.mapping.target.canvas = HighResMvp::ManifestCanvas{
				static_cast<uint32_t>(backgroundSource.width()),
				static_cast<uint32_t>(backgroundSource.height()),
				0,
				0,
			};

			HighResMvp::ManifestMappingOperation fitBackground;
			fitBackground.type = "fit";
			fitBackground.input = "background";
			fitBackground.fit = "cover";
			fitBackground.width = backgroundSource.width();
			fitBackground.height = backgroundSource.height();
			definition.mapping.operations.push_back(fitBackground);

			HighResMvp::ManifestMappingOperation trimForeground;
			trimForeground.type = "trim";
			trimForeground.input = "foreground";
			trimForeground.threshold = 16;
			definition.mapping.operations.push_back(trimForeground);

			HighResMvp::ManifestMappingOperation fitForeground;
			fitForeground.type = "fit";
			fitForeground.input = "foreground";
			fitForeground.fit = "contain";
			fitForeground.width = std::max(1, backgroundSource.width() * 98 / 100);
			fitForeground.height = std::max(1, backgroundSource.height() * 98 / 100);
			definition.mapping.operations.push_back(fitForeground);

			HighResMvp::ManifestMappingOperation composite;
			composite.type = "composite";
			composite.input = "foreground";
			composite.guide = "background";
			composite.anchor = "bottom-center";
			definition.mapping.operations.push_back(composite);

			definition.mapping.metadataJson = metadataJson(QJsonObject{
				{"mappingType", "specialty-composition"},
				{"creature", source.value(QStringLiteral("creature"))},
				{"icon", source.value(QStringLiteral("icon"))},
				{"targetResource", targetName},
				{"targetFrame", targetFrame},
				{"sourceResource", sourceName},
				{"sourceGroup", sourceGroup},
				{"sourceFrame", sourceFrame},
				{"backgroundResource", backgroundName},
			});
			group.mappings.push_back(std::move(definition));
		}
		group.ruleCount = group.mappings.size();
		if(group.ruleCount > 0)
			mappingGroups.push_back(std::move(group));
	}
	return true;
}

bool HighResMappingModel::loadCutoutBoundaries(QString & error)
{
	const QString path = configFilePath(
		QStringLiteral("highres-cutout-boundaries.json")
	);
	if(path.isEmpty())
		return true;

	QJsonObject root;
	if(!readJsonObject(path, root, error))
		return false;
	for(const QJsonValue & value : root.value(QStringLiteral("sources")).toArray())
	{
		const QJsonObject source = value.toObject();
		const QString resource = resourceName(source.value(QStringLiteral("resource")));
		if(resource.isEmpty())
			continue;

		struct BoundaryFrame
		{
			int sourceWidth = 0;
			int sourceHeight = 0;
			std::vector<HighResMvp::ManifestMappingContour> contours;
		};
		std::map<int, BoundaryFrame> boundaryFrames;
		for(const QJsonValue & frameValue :
			source.value(QStringLiteral("frames")).toArray())
		{
			const QJsonObject frame = frameValue.toObject();
			const int index = frame.value(QStringLiteral("index")).toInt(-1);
			const int sourceWidth =
				frame.value(QStringLiteral("sourceWidth")).toInt(0);
			const int sourceHeight =
				frame.value(QStringLiteral("sourceHeight")).toInt(0);
			auto contours = mappingContours(
				frame.value(QStringLiteral("paths")).toArray()
			);
			if(index < 0 || sourceWidth <= 0 || sourceHeight <= 0
				|| contours.empty())
				continue;
			boundaryFrames[index] = {
				sourceWidth,
				sourceHeight,
				std::move(contours),
			};
		}

		const auto rules = HighResModGenerator::foregroundCutoutSources();
		const auto rule = std::find_if(
			rules.begin(),
			rules.end(),
			[&resource](const HighResModGenerator::ForegroundCutoutSource & candidate)
			{
				return QString::fromStdString(candidate.source.getName())
					.compare(resource, Qt::CaseInsensitive) == 0;
			}
		);
		if(rule == rules.end() || boundaryFrames.empty())
		{
			HighResMappingGroup group;
			group.id = QStringLiteral("cutout:") + resource;
			group.category = QObject::tr("Foreground cutout mappings");
			group.title = resource;
			group.target = resource;
			group.source = resource;
			group.status = QObject::tr(
				"No configured foreground composition target uses this contour."
			);
			group.selectable = false;
			mappingGroups.push_back(std::move(group));
			continue;
		}

		const ResourcePath sourceResource(
			resource.toStdString(),
			EResType::ANIMATION
		);
		HighResModGenerator::ResourceInfo sourceInfo;
		const bool sourceInspected =
			HighResModGenerator::inspectResource(sourceResource, sourceInfo);
		const BoundaryFrame & fallbackBoundary =
			boundaryFrames.begin()->second;

		for(const std::string & targetName : rule->targets)
		{
			const ResourcePath targetResource(targetName, EResType::ANIMATION);
			HighResModGenerator::ResourceInfo targetInfo;
			const bool targetInspected =
				HighResModGenerator::inspectResource(targetResource, targetInfo)
				&& targetInfo.dimensions.isValid()
				&& targetInfo.dimensions.width() > 0
				&& targetInfo.dimensions.height() > 0;

			HighResMappingGroup group;
			group.id = QStringLiteral("cutout:%1:%2")
						   .arg(resource, QString::fromStdString(targetName));
			group.category = QObject::tr("Foreground cutout mappings");
			group.title = QString::fromStdString(targetName);
			group.target = QString::fromStdString(targetName);
			group.source = resource;
			if(!targetInspected)
			{
				group.status = QObject::tr(
					"Target resource information is unavailable."
				);
				group.selectable = false;
				mappingGroups.push_back(std::move(group));
				continue;
			}

			int frameCount = targetInfo.frameCount;
			if(sourceInspected && sourceInfo.frameCount > 0)
				frameCount = std::min(frameCount, sourceInfo.frameCount);
			frameCount = std::max(1, frameCount);
			const int outputScale = std::max(1, rule->upscaleFactor);
			const int outputWidth = std::max(
				1,
				targetInfo.dimensions.width() * outputScale
			);
			const int outputHeight = std::max(
				1,
				targetInfo.dimensions.height() * outputScale
			);

			for(int frameIndex = 0; frameIndex < frameCount; ++frameIndex)
			{
				const auto boundary = boundaryFrames.find(frameIndex);
				const BoundaryFrame & selectedBoundary =
					boundary == boundaryFrames.end()
					? fallbackBoundary
					: boundary->second;

				HighResMappingDefinition definition;
				definition.id = QStringLiteral("cutout:%1:%2:%3")
									.arg(
										resource,
										QString::fromStdString(targetName)
									)
									.arg(frameIndex);
				definition.groupId = group.id;
				definition.target = targetResource;
				definition.sources.push_back(animationSource(
					QString::fromStdString(targetName),
					"background",
					0,
					static_cast<size_t>(frameIndex)
				));
				definition.sources.push_back(animationSource(
					resource,
					"foreground",
					0,
					static_cast<size_t>(frameIndex)
				));
				definition.mapping.generic = true;
				definition.mapping.enabled = true;
				definition.mapping.id = definition.id.toStdString();
				definition.mapping.mode = "compose";
				definition.mapping.scope = "frame";
				definition.mapping.target.resourceId = targetName;
				definition.mapping.target.kind = "animation";
				definition.mapping.target.groupIndex = 0;
				definition.mapping.target.frameIndex =
					static_cast<size_t>(frameIndex);
				definition.mapping.scales = {outputScale};
				definition.mapping.processing.algorithm = "precomposed";

				HighResMvp::ManifestMappingOperation resizeBackground;
				resizeBackground.type = "resize";
				resizeBackground.input = "background";
				resizeBackground.width = outputWidth;
				resizeBackground.height = outputHeight;
				definition.mapping.operations.push_back(
					std::move(resizeBackground)
				);

				HighResMvp::ManifestMappingOperation contour;
				contour.type = "contour";
				contour.input = "foreground";
				contour.sourceWidth = selectedBoundary.sourceWidth;
				contour.sourceHeight = selectedBoundary.sourceHeight;
				contour.contours = selectedBoundary.contours;
				definition.mapping.operations.push_back(std::move(contour));

				HighResMvp::ManifestMappingOperation trim;
				trim.type = "trim";
				trim.input = "foreground";
				trim.threshold = 0;
				definition.mapping.operations.push_back(std::move(trim));

				HighResMvp::ManifestMappingOperation fit;
				fit.type = "fit";
				fit.input = "foreground";
				fit.fit = "contain";
				fit.width = std::max(1, outputWidth * 98 / 100);
				fit.height = std::max(1, outputHeight * 98 / 100);
				definition.mapping.operations.push_back(std::move(fit));

				HighResMvp::ManifestMappingOperation composite;
				composite.type = "composite";
				composite.input = "foreground";
				composite.guide = "background";
				composite.anchor = "center";
				definition.mapping.operations.push_back(std::move(composite));

				definition.mapping.metadataJson = metadataJson(QJsonObject{
					{"mappingType", "foreground-cutout"},
					{"sourceResource", resource},
					{"targetResource", QString::fromStdString(targetName)},
					{"backgroundResource", QString::fromStdString(targetName)},
					{"targetFrame", frameIndex},
					{"sourceFrame", frameIndex},
					{"sourceUpscaleFactor", outputScale},
				});
				group.mappings.push_back(std::move(definition));
			}
			group.ruleCount = group.mappings.size();
			if(group.ruleCount > 0)
			{
				group.status = QObject::tr(
					"Manual contour projected to all frames; target background preserved."
				);
				mappingGroups.push_back(std::move(group));
			}
		}
	}
	return true;
}

void HighResMappingModel::loadSelection()
{
	QSettings settings(QStringLiteral("VCMI"), QStringLiteral("HighResGenerator"));
	const QStringList values =
		settings.value(QStringLiteral("selectedMappings")).toStringList();
	const QSet<QString> selected(values.begin(), values.end());
	setSelectedGroupIds(selected);
}
}
