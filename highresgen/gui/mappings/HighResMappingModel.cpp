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

#include "../common/HighResDialogHelpers.h"

#include "../../core/generation/HighResModGenerator.h"
#include "../../core/generation/internal/HighResGenerationInternal.h"
#include "../../realesrgan_mvp/src/SpecializedMapping.h"
#include "../../../lib/VCMIDirs.h"
#include "../../../lib/json/JsonNode.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QSettings>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace
{
constexpr const char * defaultSourceId = "data";
constexpr const char * defaultConfigName = "Real-ESRGAN";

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
	const QByteArray data = file.readAll();
	try
	{
		JsonParsingSettings settings;
		settings.strict = true;
		const JsonNode parsed(
			data.constData(),
			static_cast<size_t>(data.size()),
			settings,
			path.toStdString()
		);
		const QJsonDocument document = QJsonDocument::fromJson(
			QByteArray::fromStdString(parsed.toCompactString())
		);
		if(!document.isObject())
		{
			error = QObject::tr("Mapping configuration %1 has no object root.")
						.arg(path);
			return false;
		}
		object = document.object();
		return true;
	}
	catch(const std::exception & exception)
	{
		error = QObject::tr("Invalid mapping configuration %1: %2")
					.arg(path, exception.what());
	}
	return false;
}

QString userMappingPath()
{
	return QDir(QCoreApplication::applicationDirPath())
		.filePath(QStringLiteral("config/highres-user-mappings.json"));
}

QJsonObject resourcePathJson(const ResourcePath & resource)
{
	return {
		{"name", QString::fromStdString(resource.getName())},
		{"type", static_cast<int>(resource.getType())},
	};
}

bool resourcePathFromJson(
	const QJsonObject & object,
	ResourcePath & resource,
	QString & error
)
{
	const QString name = object.value("name").toString().trimmed();
	const QJsonValue typeValue = object.value("type");
	if(name.isEmpty() || !typeValue.isDouble())
	{
		error = QObject::tr("A saved mapping contains an invalid resource path.");
		return false;
	}
	resource = ResourcePath(
		name.toStdString(),
		static_cast<EResType>(typeValue.toInt())
	);
	return true;
}

QJsonObject mappingOperationJson(
	const HighResMvp::ManifestMappingOperation & operation
)
{
	QJsonArray contours;
	for(const HighResMvp::ManifestMappingContour & contour : operation.contours)
	{
		QJsonArray points;
		for(const HighResMvp::ManifestMappingContourPoint & point : contour.points)
			points.append(QJsonArray{point.x, point.y});
		contours.append(QJsonObject{
			{"include", contour.include},
			{"points", points},
		});
	}
	return {
		{"type", QString::fromStdString(operation.type)},
		{"input", QString::fromStdString(operation.input)},
		{"output", QString::fromStdString(operation.output)},
		{"guide", QString::fromStdString(operation.guide)},
		{"fit", QString::fromStdString(operation.fit)},
		{"anchor", QString::fromStdString(operation.anchor)},
		{"mode", QString::fromStdString(operation.mode)},
		{"color", QString::fromStdString(operation.color)},
		{"x", operation.x},
		{"y", operation.y},
		{"width", operation.width},
		{"height", operation.height},
		{"left", operation.left},
		{"top", operation.top},
		{"opacity", operation.opacity},
		{"angle", operation.angle},
		{"tolerance", operation.tolerance},
		{"threshold", operation.threshold},
		{"sourceWidth", operation.sourceWidth},
		{"sourceHeight", operation.sourceHeight},
		{"horizontal", operation.horizontal},
		{"vertical", operation.vertical},
		{"scaleWithOutput", operation.scaleWithOutput},
		{"contours", contours},
	};
}

HighResMvp::ManifestMappingOperation mappingOperationFromJson(
	const QJsonObject & object
)
{
	HighResMvp::ManifestMappingOperation operation;
	operation.type = object.value("type").toString().toStdString();
	operation.input = object.value("input").toString().toStdString();
	operation.output = object.value("output").toString().toStdString();
	operation.guide = object.value("guide").toString().toStdString();
	operation.fit = object.value("fit").toString(QStringLiteral("contain")).toStdString();
	operation.anchor = object.value("anchor").toString().toStdString();
	operation.mode = object.value("mode").toString().toStdString();
	operation.color = object.value("color").toString().toStdString();
	operation.x = object.value("x").toDouble();
	operation.y = object.value("y").toDouble();
	operation.width = object.value("width").toDouble();
	operation.height = object.value("height").toDouble();
	operation.left = object.value("left").toDouble();
	operation.top = object.value("top").toDouble();
	operation.opacity = object.value("opacity").toDouble(1.0);
	operation.angle = object.value("angle").toDouble(0.0);
	operation.tolerance = object.value("tolerance").toInt();
	operation.threshold = object.value("threshold").toInt();
	operation.sourceWidth = object.value("sourceWidth").toInt();
	operation.sourceHeight = object.value("sourceHeight").toInt();
	operation.horizontal = object.value("horizontal").toBool();
	operation.vertical = object.value("vertical").toBool();
	operation.scaleWithOutput =
		object.value("scaleWithOutput").toBool(false);
	for(const QJsonValue & contourValue : object.value("contours").toArray())
	{
		const QJsonObject contourObject = contourValue.toObject();
		HighResMvp::ManifestMappingContour contour;
		contour.include = contourObject.value("include").toBool(true);
		for(const QJsonValue & pointValue : contourObject.value("points").toArray())
		{
			const QJsonArray point = pointValue.toArray();
			if(point.size() == 2 && point.at(0).isDouble() && point.at(1).isDouble())
			{
				contour.points.push_back({
					point.at(0).toDouble(),
					point.at(1).toDouble(),
				});
			}
		}
		operation.contours.push_back(std::move(contour));
	}
	return operation;
}

QJsonObject mappingDefinitionJson(
	const HighResUi::HighResMappingDefinition & definition
)
{
	QJsonArray sources;
	for(const HighResUi::HighResMappingSource & source : definition.sources)
	{
		QJsonObject sourceObject{
			{"resource", resourcePathJson(source.resource)},
			{"type", static_cast<int>(source.type)},
			{"role", QString::fromStdString(source.role)},
		};
		if(source.groupIndex)
			sourceObject["groupIndex"] = static_cast<qint64>(*source.groupIndex);
		if(source.frameIndex)
			sourceObject["frameIndex"] = static_cast<qint64>(*source.frameIndex);
		if(!source.path.isEmpty())
			sourceObject["path"] = source.path;
		if(!source.entry.isEmpty())
			sourceObject["entry"] = source.entry;
		sources.append(sourceObject);
	}

	QJsonArray operations;
	for(const HighResMvp::ManifestMappingOperation & operation :
		definition.mapping.operations)
		operations.append(mappingOperationJson(operation));

	QJsonObject target{
		{"resource", resourcePathJson(definition.target)},
		{"resourceId", QString::fromStdString(definition.mapping.target.resourceId)},
		{"kind", QString::fromStdString(definition.mapping.target.kind)},
	};
	if(definition.mapping.target.groupIndex)
		target["groupIndex"] = static_cast<qint64>(*definition.mapping.target.groupIndex);
	if(definition.mapping.target.frameIndex)
		target["frameIndex"] = static_cast<qint64>(*definition.mapping.target.frameIndex);
	if(definition.mapping.target.canvas)
	{
		target["canvas"] = QJsonObject{
			{"width", static_cast<qint64>(definition.mapping.target.canvas->width)},
			{"height", static_cast<qint64>(definition.mapping.target.canvas->height)},
			{"left", definition.mapping.target.canvas->left},
			{"top", definition.mapping.target.canvas->top},
		};
	}

	return {
		{"id", definition.id},
		{"groupId", definition.groupId},
		{"target", target},
		{"sources", sources},
		{"mapping", QJsonObject{
			{"mode", QString::fromStdString(definition.mapping.mode)},
			{"scope", QString::fromStdString(definition.mapping.scope)},
			{"enabled", definition.mapping.enabled},
			{"generic", definition.mapping.generic},
			{"algorithm", QString::fromStdString(
				definition.mapping.processing.algorithm
			)},
			{"metadataJson", QString::fromStdString(
				definition.mapping.metadataJson
			)},
			{"operations", operations},
		}},
	};
}

bool mappingDefinitionFromJson(
	const QJsonObject & object,
	HighResUi::HighResMappingDefinition & definition,
	QString & error
)
{
	definition = {};
	definition.id = object.value("id").toString();
	definition.groupId = object.value("groupId").toString();
	if(definition.id.isEmpty() || definition.groupId.isEmpty())
	{
		error = QObject::tr("A saved mapping has no id.");
		return false;
	}

	const QJsonObject target = object.value("target").toObject();
	if(!resourcePathFromJson(
			target.value("resource").toObject(),
			definition.target,
			error
		))
		return false;
	definition.mapping.target.resourceId =
		target.value("resourceId").toString().toStdString();
	definition.mapping.target.kind =
		target.value("kind").toString().toStdString();
	if(target.value("groupIndex").isDouble())
	{
		definition.mapping.target.groupIndex = static_cast<size_t>(
			target.value("groupIndex").toInt()
		);
	}
	if(target.value("frameIndex").isDouble())
	{
		definition.mapping.target.frameIndex = static_cast<size_t>(
			target.value("frameIndex").toInt()
		);
	}
	if(target.value("canvas").isObject())
	{
		const QJsonObject canvas = target.value("canvas").toObject();
		definition.mapping.target.canvas = HighResMvp::ManifestCanvas{
			static_cast<uint32_t>(canvas.value("width").toInt()),
			static_cast<uint32_t>(canvas.value("height").toInt()),
			canvas.value("left").toInt(),
			canvas.value("top").toInt(),
		};
	}

	for(const QJsonValue & sourceValue : object.value("sources").toArray())
	{
		const QJsonObject sourceObject = sourceValue.toObject();
		HighResUi::HighResMappingSource source;
		if(!resourcePathFromJson(
				sourceObject.value("resource").toObject(),
				source.resource,
				error
			))
			return false;
		source.type = static_cast<HighResMvp::ManifestInputType>(
			sourceObject.value("type").toInt()
		);
		source.role = sourceObject.value("role").toString("base").toStdString();
		if(sourceObject.value("groupIndex").isDouble())
		{
			source.groupIndex = static_cast<size_t>(
				sourceObject.value("groupIndex").toInt()
			);
		}
		if(sourceObject.value("frameIndex").isDouble())
		{
			source.frameIndex = static_cast<size_t>(
				sourceObject.value("frameIndex").toInt()
			);
		}
		source.path = sourceObject.value("path").toString();
		source.entry = sourceObject.value("entry").toString();
		definition.sources.push_back(std::move(source));
	}
	if(definition.sources.empty())
	{
		error = QObject::tr("Saved mapping %1 has no source resources.")
					.arg(definition.id);
		return false;
	}

	const QJsonObject mapping = object.value("mapping").toObject();
	definition.mapping.enabled = mapping.value("enabled").toBool(true);
	definition.mapping.generic = mapping.value("generic").toBool(true);
	definition.mapping.mode = mapping.value("mode").toString("replace").toStdString();
	definition.mapping.scope = mapping.value("scope").toString().toStdString();
	definition.mapping.processing.algorithm =
		mapping.value("algorithm").toString().toStdString();
	definition.mapping.metadataJson =
		mapping.value("metadataJson").toString("{}").toStdString();
	for(const QJsonValue & operationValue : mapping.value("operations").toArray())
		definition.mapping.operations.push_back(
			mappingOperationFromJson(operationValue.toObject())
		);
	definition.modified = true;
	return true;
}

std::string metadataJson(const QJsonObject & object)
{
	return QJsonDocument(object)
		.toJson(QJsonDocument::Compact)
		.toStdString();
}

bool frameSize(
	const ResourcePath & resource,
	size_t group,
	size_t frame,
	QSize & size
)
{
	if(HighResModGenerator::resourceFrameSize(resource, group, frame, size))
		return true;

	QImage image;
	HighResModGenerator::ResourceInfo info;
	if(!HighResModGenerator::loadResourceFrame(
		   resource,
		   group,
		   frame,
		   image,
		   info
	   )
		|| image.isNull())
	{
		return false;
	}
	size = image.size();
	return true;
}

HighResMvp::ManifestMapping baseMapping(
	const QString & id,
	const QString & target,
	EResType type,
	const QString & algorithm
)
{
	HighResMvp::ManifestMapping mapping;
	mapping.generic = true;
	mapping.enabled = true;
	mapping.id = id.toStdString();
	mapping.mode = algorithm == "special.spellint"
		? "compose"
		: "replace";
	mapping.scope = type == EResType::ANIMATION ? "frame" : "resource";
	mapping.target.resourceId = target.toStdString();
	mapping.target.kind = type == EResType::ANIMATION ? "animation" : "image";
	mapping.processing.algorithm = algorithm.toStdString();
	return mapping;
}

std::string resourceMatchName(const ResourcePath & resource)
{
	std::string name = resource.getName();
	for(const std::string_view prefix : {"DATA/", "SPRITES/"})
	{
		if(name.starts_with(prefix))
		{
			name.erase(0, prefix.size());
			break;
		}
	}
	return name;
}

struct SelectedResourceIndex
{
	std::unordered_map<std::string, const ResourcePath *> exactByKey;
	std::unordered_map<std::string, const ResourcePath *> byMatchNameAndType;
	std::unordered_map<std::string, const ResourcePath *> byMatchName;

	explicit SelectedResourceIndex(const std::vector<ResourcePath> & resources)
	{
		exactByKey.reserve(resources.size());
		byMatchNameAndType.reserve(resources.size());
		byMatchName.reserve(resources.size());
		for(const ResourcePath & resource : resources)
		{
			const std::string typeSuffix =
				"|" + std::to_string(static_cast<int>(resource.getType()));
			exactByKey.try_emplace(resource.getName() + typeSuffix, &resource);
			const std::string matchName = resourceMatchName(resource);
			byMatchNameAndType[matchName + typeSuffix] = &resource;
			byMatchName.try_emplace(matchName, &resource);
		}
	}

	const ResourcePath * find(const ResourcePath & target) const
	{
		const std::string typeSuffix =
			"|" + std::to_string(static_cast<int>(target.getType()));
		if(const auto it = exactByKey.find(target.getName() + typeSuffix);
			it != exactByKey.end())
		{
			return it->second;
		}
		const std::string matchName = resourceMatchName(target);
		if(const auto it = byMatchNameAndType.find(matchName + typeSuffix);
			it != byMatchNameAndType.end())
		{
			return it->second;
		}
		if(const auto it = byMatchName.find(matchName);
			it != byMatchName.end())
		{
			return it->second;
		}
		return nullptr;
	}
};

HighResUi::HighResMappingDefinition mappedDefinition(
	const HighResUi::HighResMappingDefinition & definition,
	const ResourcePath & target
)
{
	HighResUi::HighResMappingDefinition result = definition;
	result.target = target;
	result.mapping.target.resourceId = target.getName();
	result.mapping.target.kind =
		target.getType() == EResType::ANIMATION ? "animation" : "image";
	return result;
}
}

namespace HighResUi
{
bool HighResMappingModel::load(
	const QString & sourceId,
	const QString & configName,
	QString & error
)
{
	mappingGroups.clear();
	configuredSourceId = sourceId.trimmed().isEmpty()
		? QString::fromLatin1(defaultSourceId)
		: sourceId.trimmed();
	configuredConfigName = sourceConfigName(configName);
	QElapsedTimer timer;
	timer.start();
	if(!loadConfiguredMappings(error))
		return false;
	logGlobal->debug("HD mapping load stage configured: %lld ms", timer.elapsed());
	timer.restart();
	loadUserMappings();
	loadSelection();
	logGlobal->debug("HD mapping load stage overrides: %lld ms", timer.elapsed());
	return true;
}

const std::vector<HighResMappingGroup> & HighResMappingModel::groups() const
{
	return mappingGroups;
}

HighResMappingGroup * HighResMappingModel::findGroup(const QString & id)
{
	const auto found = std::find_if(
		mappingGroups.begin(),
		mappingGroups.end(),
		[&id](const HighResMappingGroup & group)
		{
			return group.id == id;
		}
	);
	return found == mappingGroups.end() ? nullptr : &*found;
}

const HighResMappingGroup * HighResMappingModel::findGroup(
	const QString & id
) const
{
	const auto found = std::find_if(
		mappingGroups.begin(),
		mappingGroups.end(),
		[&id](const HighResMappingGroup & group)
		{
			return group.id == id;
		}
	);
	return found == mappingGroups.end() ? nullptr : &*found;
}

HighResMappingDefinition * HighResMappingModel::findMapping(
	const QString & groupId,
	size_t index
)
{
	HighResMappingGroup * group = findGroup(groupId);
	if(group == nullptr || index >= group->mappings.size())
		return nullptr;
	return &group->mappings[index];
}

void HighResMappingModel::setGroup(const HighResMappingGroup & group)
{
	const auto found = std::find_if(
		mappingGroups.begin(),
		mappingGroups.end(),
		[&group](const HighResMappingGroup & candidate)
		{
			return candidate.id == group.id;
		}
	);
	if(found == mappingGroups.end())
		mappingGroups.push_back(group);
	else
		*found = group;
}

bool HighResMappingModel::removeMapping(
	const QString & groupId,
	size_t index
)
{
	HighResMappingGroup * group = findGroup(groupId);
	if(group == nullptr || index >= group->mappings.size())
		return false;
	group->mappings.erase(group->mappings.begin() + index);
	group->ruleCount = group->mappings.size();
	if(group->mappings.empty())
	{
		const auto found = std::find_if(
			mappingGroups.begin(),
			mappingGroups.end(),
			[&groupId](const HighResMappingGroup & candidate)
			{
				return candidate.id == groupId;
			}
		);
		if(found != mappingGroups.end())
			mappingGroups.erase(found);
	}
	return true;
}

void HighResMappingModel::loadUserMappings()
{
	QFile file(userMappingPath());
	if(!file.exists() || !file.open(QIODevice::ReadOnly))
		return;

	const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
	if(!document.isObject())
		return;

	for(const QJsonValue & groupValue :
		document.object().value("groups").toArray())
	{
		const QJsonObject groupObject = groupValue.toObject();
		const QString groupId = groupObject.value("id").toString();
		if(groupId.isEmpty())
			continue;

		std::vector<HighResMappingDefinition> savedMappings;
		QString error;
		for(const QJsonValue & mappingValue :
			groupObject.value("mappings").toArray())
		{
			HighResMappingDefinition definition;
			if(mappingDefinitionFromJson(
					mappingValue.toObject(),
					definition,
					error
				))
			{
				savedMappings.push_back(std::move(definition));
			}
		}

		const bool custom =
			groupId.startsWith(QStringLiteral("custom:"));
		const bool partial = groupObject.value("partial").toBool(!custom);
		if(partial && !custom)
		{
			HighResMappingGroup * existing = findGroup(groupId);
			if(existing == nullptr)
				continue;
			for(const HighResMappingDefinition & saved : savedMappings)
			{
				const auto current = std::find_if(
					existing->mappings.begin(),
					existing->mappings.end(),
					[&saved](const HighResMappingDefinition & candidate)
					{
						return candidate.id == saved.id;
					}
				);
				if(current != existing->mappings.end())
					*current = saved;
			}
			continue;
		}

		HighResMappingGroup group;
		group.id = groupId;
		group.category = groupObject.value("category").toString(
			QObject::tr("User mappings")
		);
		group.title = groupObject.value("title").toString(group.id);
		group.target = groupObject.value("target").toString();
		group.source = groupObject.value("source").toString();
		group.status = groupObject.value("status").toString(
			QObject::tr("User-defined mapping")
		);
		group.selectable = groupObject.value("selectable").toBool(true);
		group.required = groupObject.value("required").toBool(false);

		const auto existingGroup = std::find_if(
			mappingGroups.begin(),
			mappingGroups.end(),
			[&group](const HighResMappingGroup & candidate)
			{
				return candidate.id == group.id;
			}
		);
		if(existingGroup != mappingGroups.end())
			mappingGroups.erase(existingGroup);

		group.mappings = std::move(savedMappings);
		group.ruleCount = group.mappings.size();
		if(group.ruleCount > 0)
			mappingGroups.push_back(std::move(group));
	}
}

bool HighResMappingModel::saveUserMappings(QString & error) const
{
	error.clear();
	QJsonArray groups;
	for(const HighResMappingGroup & group : mappingGroups)
	{
		const bool custom =
			group.id.startsWith(QStringLiteral("custom:"));
		QJsonArray mappings;
		for(const HighResMappingDefinition & definition : group.mappings)
		{
			if(custom || definition.modified)
				mappings.append(mappingDefinitionJson(definition));
		}
		if(mappings.isEmpty())
			continue;
		groups.append(QJsonObject{
			{"id", group.id},
			{"category", group.category},
			{"title", group.title},
			{"target", group.target},
			{"source", group.source},
			{"status", group.status},
			{"selectable", group.selectable},
			{"required", group.required},
			{"partial", !custom},
			{"mappings", mappings},
		});
	}

	const QJsonObject document{
		{"version", 2},
		{"groups", groups},
	};
	const QString path = userMappingPath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	QSaveFile file(path);
	if(!file.open(QIODevice::WriteOnly))
	{
		error = file.errorString();
		return false;
	}
	const QByteArray data =
		QJsonDocument(document).toJson(QJsonDocument::Indented);
	if(file.write(data) != data.size())
	{
		error = file.errorString();
		file.cancelWriting();
		return false;
	}
	if(!file.commit())
	{
		error = file.errorString();
		return false;
	}
	return true;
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

void HighResMappingModel::setGroupSelected(
	const QString & groupId,
	bool selected
)
{
	if(HighResMappingGroup * group = findGroup(groupId))
		group->selected = group->selectable && selected;
}

void HighResMappingModel::saveSelection() const
{
	QSettings settings(QStringLiteral("VCMI"), QStringLiteral("HighResGenerator"));
	QStringList selected;
	QStringList deselected;
	for(const HighResMappingGroup & group : mappingGroups)
	{
		if(!group.selectable)
			continue;
		if(group.selected)
			selected.push_back(group.id);
		else
			deselected.push_back(group.id);
	}
	settings.setValue(QStringLiteral("selectedMappings"), selected);
	settings.setValue(QStringLiteral("deselectedMappings"), deselected);
}

std::vector<HighResMappingDefinition>
HighResMappingModel::selectedMappingsForResources(
	const std::vector<ResourcePath> & resources
) const
{
	std::vector<HighResMappingDefinition> result;
	if(resources.empty())
		return result;
	const SelectedResourceIndex index(resources);
	for(const HighResMappingGroup & group : mappingGroups)
	{
		if(!group.selectable || !group.selected)
			continue;
		for(const HighResMappingDefinition & definition : group.mappings)
		{
			if(const ResourcePath * target = index.find(definition.target))
				result.push_back(mappedDefinition(definition, *target));
		}
	}
	return result;
}

size_t HighResMappingModel::selectedRuleCountForResources(
	const std::vector<ResourcePath> & resources
) const
{
	if(resources.empty())
		return 0;
	const SelectedResourceIndex index(resources);
	size_t count = 0;
	for(const HighResMappingGroup & group : mappingGroups)
	{
		if(!group.selectable || !group.selected)
			continue;
		for(const HighResMappingDefinition & definition : group.mappings)
		{
			if(index.find(definition.target) != nullptr)
				++count;
		}
	}
	return count;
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
	if(resources.empty())
		return 0;
	const SelectedResourceIndex index(resources);
	size_t result = 0;
	for(const HighResMappingGroup & group : mappingGroups)
	{
		if(!group.selectable || !group.selected)
			continue;
		const auto mapping = std::find_if(
			group.mappings.begin(),
			group.mappings.end(),
			[&index](const HighResMappingDefinition & definition)
			{
				return index.find(definition.target) != nullptr;
			}
		);
		if(mapping != group.mappings.end())
			++result;
	}
	return result;
}

bool HighResMappingModel::loadConfiguredMappings(QString & error)
{
	struct ConfigReference
	{
		QString physicalPath;
		QString entry;
		std::optional<size_t> groupIndex;
		std::optional<size_t> frameIndex;
		ResourcePath resource;
	};

	const QString sourceDirectoryName =
		sourceConfigDirectoryName(configuredSourceId);
	const QString configDirectoryName =
		sourceConfigName(configuredConfigName);
	const auto appendConfigMappingRoot = [](
		QStringList & roots,
		const QString & configDir
	)
	{
		const QString mappingSubDir =
			QDir(configDir).filePath(QStringLiteral("Mapping"));
		if(QFileInfo(mappingSubDir).isDir())
			roots.push_back(mappingSubDir);
		else
			roots.push_back(configDir);
	};
	QStringList mappingRoots;
	appendConfigMappingRoot(
		mappingRoots,
		sourceConfigDirectory(sourceDirectoryName, configDirectoryName)
	);
	for(const auto & path : VCMIDirs::get().dataPaths())
	{
		appendConfigMappingRoot(
			mappingRoots,
			QString::fromStdWString(
				(
					path
					/ "config"
					/ "aihd"
					/ sourceDirectoryName.toStdWString()
					/ configDirectoryName.toStdWString()
				).wstring()
			)
		);
	}
	if(
		sourceDirectoryName.compare(
			QStringLiteral("data"),
		   Qt::CaseInsensitive
		) == 0
		&& configDirectoryName.compare(
			QString::fromLatin1(defaultConfigName),
			Qt::CaseInsensitive
		) == 0
	)
	{
		mappingRoots.push_back(
			QDir(QCoreApplication::applicationDirPath())
				.filePath(QStringLiteral("config/mappings"))
		);
		for(const auto & path : VCMIDirs::get().dataPaths())
		{
			mappingRoots.push_back(
				QString::fromStdWString(
					(path / "config" / "mappings").wstring()
				)
			);
		}
	}
	mappingRoots.removeDuplicates();

	QStringList mappingFiles;
	QSet<QString> seenMappingFiles;
	for(const QString & root : mappingRoots)
	{
		const QDir directory(root);
		if(!directory.exists())
			continue;
		QDirIterator iterator(
			directory.absolutePath(),
			{QStringLiteral("MAPPING.JSON")},
			QDir::Files,
			QDirIterator::Subdirectories
		);
		while(iterator.hasNext())
		{
			const QString path = QFileInfo(iterator.next()).canonicalFilePath();
			if(path.isEmpty() || seenMappingFiles.contains(path))
				continue;
			seenMappingFiles.insert(path);
			mappingFiles.push_back(path);
		}
	}
	QStringList imageProcessRoots;
	imageProcessRoots.push_back(
		sourceConfigImageProcessDirectory(sourceDirectoryName, configDirectoryName)
	);
	for(const auto & path : VCMIDirs::get().dataPaths())
	{
		imageProcessRoots.push_back(
			QString::fromStdWString(
				(
					path
					/ "config"
					/ "aihd"
					/ sourceDirectoryName.toStdWString()
					/ configDirectoryName.toStdWString()
					/ "ImageProcess"
				).wstring()
			)
		);
	}
	imageProcessRoots.removeDuplicates();
	QStringList imageProcessFiles;
	QSet<QString> seenImageProcessFiles;
	for(const QString & root : imageProcessRoots)
	{
		const QDir directory(root);
		if(!directory.exists())
			continue;
		const QFileInfoList entries = directory.entryInfoList(
			{QStringLiteral("*.json")},
			QDir::Files,
			QDir::Name
		);
		for(const QFileInfo & info : entries)
		{
			const QString path = info.canonicalFilePath();
			if(path.isEmpty() || seenImageProcessFiles.contains(path))
				continue;
			seenImageProcessFiles.insert(path);
			imageProcessFiles.push_back(path);
		}
	}
	std::sort(mappingFiles.begin(), mappingFiles.end());
	std::sort(imageProcessFiles.begin(), imageProcessFiles.end());
	if(mappingFiles.empty() && imageProcessFiles.empty())
		return true;

	using CategorizedResources = std::map<
		HighResModGenerator::EResourceCategory,
		std::vector<ResourcePath>
	>;
	std::optional<CategorizedResources> catalog;
	std::map<QString, ResourcePath> resourceCache;
	size_t configuredCount = 0;
	size_t configuredMaskCount = 0;
	const auto parseReference = [](
		const QString & value,
		ConfigReference & reference
	)
	{
		const qsizetype separator = value.indexOf(QLatin1Char('|'));
		const QString body = separator >= 0
			? value.mid(separator + 1)
			: value;
		reference.physicalPath = separator >= 0
			? value.left(separator)
			: QString();
		reference.groupIndex.reset();
		reference.frameIndex.reset();

		QString entry = body;
		const qsizetype frameSeparator = body.lastIndexOf(QLatin1Char(':'));
		if(frameSeparator > 0)
		{
			const qsizetype groupSeparator = body.lastIndexOf(
				QLatin1Char(':'),
				frameSeparator - 1
			);
			if(groupSeparator > 0)
			{
				bool groupOk = false;
				bool frameOk = false;
				const qulonglong group = body
					.mid(groupSeparator + 1, frameSeparator - groupSeparator - 1)
					.toULongLong(&groupOk);
				const qulonglong frame = body
					.mid(frameSeparator + 1)
					.toULongLong(&frameOk);
				if(groupOk && frameOk)
				{
					entry = body.left(groupSeparator);
					reference.groupIndex = static_cast<size_t>(group);
					reference.frameIndex = static_cast<size_t>(frame);
				}
			}
		}

		reference.entry = entry;
		reference.resource = ResourcePath(
			QFileInfo(reference.entry).fileName().toStdString()
		);
		return !reference.entry.isEmpty()
			&& reference.resource.getType() != EResType::OTHER;
	};

	const auto resolvePhysicalReference = [](ConfigReference & reference)
	{
		if(reference.physicalPath.isEmpty())
			return;

		QStringList candidates{
			QFileInfo(reference.physicalPath).absoluteFilePath(),
		};
		for(const auto & dataPath : VCMIDirs::get().dataPaths())
			candidates.push_back(
				QDir(QString::fromStdWString(dataPath.wstring()))
					.filePath(reference.physicalPath)
			);
		candidates.removeDuplicates();

		for(const QString & candidate : candidates)
		{
			const QFileInfo info(candidate);
			if(!info.exists())
				continue;

			reference.physicalPath = info.canonicalFilePath();
			if(info.isFile())
			{
				const QString suffix = info.suffix().toLower();
				if(suffix != QStringLiteral("lod")
					&& suffix != QStringLiteral("pac")
					&& suffix != QStringLiteral("zip"))
				{
					reference.entry.clear();
				}
			}
			return;
		}
		reference.physicalPath.clear();
	};

	const auto resolveReference = [
		&resourceCache,
		&catalog
	](
		ConfigReference & reference
	)
	{
		const QString cacheKey =
			reference.physicalPath + QLatin1Char('|') + reference.entry;
		const auto cached = resourceCache.find(cacheKey);
		if(cached != resourceCache.end())
		{
			reference.resource = cached->second;
			return true;
		}

		const EResType type = reference.resource.getType();
		const QString entryName = QFileInfo(reference.entry).fileName();
		QStringList candidates{
			reference.entry,
			QStringLiteral("SPRITES/") + entryName,
			QStringLiteral("DATA/") + entryName,
		};
		const QString physicalLower = reference.physicalPath.toLower();
		if(physicalLower.contains(QStringLiteral("h3sprite")))
			candidates.push_front(QStringLiteral("SPRITES/") + entryName);
		if(physicalLower.contains(QStringLiteral("h3bitmap")))
			candidates.push_front(QStringLiteral("DATA/") + entryName);
		candidates.removeDuplicates();

		HighResModGenerator::ResourceInfo info;
		for(const QString & candidate : candidates)
		{
			const ResourcePath resource(candidate.toStdString(), type);
			if(HighResModGenerator::inspectResource(resource, info))
			{
				reference.resource = resource;
				resourceCache.emplace(cacheKey, resource);
				return true;
			}
		}

		if(!catalog)
		{
			QElapsedTimer catalogTimer;
			catalogTimer.start();
			catalog = HighResModGenerator::categorizedResources();
			logGlobal->debug(
				"HD configured mapping resource catalog fallback: %lld ms",
				catalogTimer.elapsed()
			);
		}

		const std::string wantedName = resourceMatchName(reference.resource);
		for(const auto & [category, resources] : *catalog)
		{
			static_cast<void>(category);
			for(const ResourcePath & resource : resources)
			{
				if(resource.getType() == type
					&& resourceMatchName(resource) == wantedName)
				{
					reference.resource = resource;
					resourceCache.emplace(cacheKey, resource);
					return true;
				}
			}
		}
		return false;
	};

	const auto normalizedFit = [](QString value)
	{
		value = value.trimmed().toUpper();
		if(value == QStringLiteral("STRETCH"))
			return std::string("stretch");
		if(value == QStringLiteral("COVER"))
			return std::string("cover");
		return std::string("contain");
	};

	for(const QString & mappingFile : mappingFiles)
	{
		const size_t configuredBefore = configuredCount;
		QElapsedTimer fileTimer;
		fileTimer.start();
		QJsonObject document;
		QString readError;
		if(!readJsonObject(mappingFile, document, readError))
		{
			logGlobal->warn(
				"HD mapping configuration skipped: %s",
				readError.toStdString()
			);
			continue;
		}

		const QFileInfo fileInfo(mappingFile);
		const QString mappingDirectory = fileInfo.absolutePath();
		const QString mappingName = QFileInfo(mappingDirectory).fileName();
		const QJsonObject rootProcess =
			document.value(QStringLiteral("process")).toObject();
		const QJsonObject masks =
			document.value(QStringLiteral("masks")).toObject();
		std::map<std::string, HighResMappingGroup> configuredGroups;

		for(const QJsonValue & entryValue :
			document.value(QStringLiteral("mapping")).toArray())
		{
			const QJsonObject entry = entryValue.toObject();
			const QString targetText =
				entry.value(QStringLiteral("target")).toString();
			const QString sourceText =
				entry.value(QStringLiteral("source")).toString();
			ConfigReference target;
			ConfigReference source;
			if(!parseReference(targetText, target)
				|| !parseReference(sourceText, source)
				|| !resolveReference(target)
				|| !resolveReference(source))
			{
				logGlobal->warn(
					"HD mapping configuration entry skipped in %s: %s -> %s",
					mappingFile.toStdString(),
					sourceText.toStdString(),
					targetText.toStdString()
				);
				continue;
			}
			resolvePhysicalReference(source);

			QSize targetSize;
			if(!frameSize(
				   target.resource,
				   target.groupIndex.value_or(0),
				   target.frameIndex.value_or(0),
				   targetSize
			   ))
			{
				logGlobal->warn(
					"HD mapping target frame is unavailable in %s: %s",
					mappingFile.toStdString(),
					targetText.toStdString()
				);
				continue;
			}

			const QJsonObject entryProcess =
				entry.value(QStringLiteral("process")).toObject();
			const bool entryHasExplicitFit =
				entryProcess.contains(QStringLiteral("fit"))
				&& !entryProcess.value(QStringLiteral("fit"))
					.toString()
					.trimmed()
					.isEmpty();
			QJsonObject process = rootProcess;
			for(const QString & key : entryProcess.keys())
			{
				if(key == QStringLiteral("flagport")
					&& process.value(key).isObject()
					&& entryProcess.value(key).isObject())
				{
					QJsonObject mergedFlagport = process.value(key).toObject();
					const QJsonObject entryFlagport = entryProcess.value(key).toObject();
					for(auto it = entryFlagport.begin(); it != entryFlagport.end(); ++it)
						mergedFlagport[it.key()] = it.value();
					process[key] = mergedFlagport;
				}
				else
				{
					process[key] = entryProcess.value(key);
				}
			}
			const std::string fit = normalizedFit(
				process.value(QStringLiteral("fit")).toString()
			);
			const QString configuredAlgorithm = process
				.value(QStringLiteral("algorithm"))
				.toString()
				.trimmed();
			const bool specializedAlgorithm = HighResMvp::isSpecializedMappingAlgorithm(
				configuredAlgorithm.toStdString()
			);
			if(
				!configuredAlgorithm.isEmpty()
				&& !specializedAlgorithm
				&& configuredAlgorithm != QStringLiteral("precomposed")
				&& configuredAlgorithm != QStringLiteral("realesrgan")
			)
			{
				logGlobal->warn(
					"HD mapping configuration entry skipped in %s: "
					"unknown process algorithm '%s'",
					mappingFile.toStdString(),
					configuredAlgorithm.toStdString()
				);
				continue;
			}
			const QString configuredCutout = process
				.value(QStringLiteral("cutout"))
				.toString()
				.trimmed()
				.toUpper();
			const QJsonArray configuredInputs =
				process.value(QStringLiteral("inputs")).toArray();
			const QJsonArray configuredOperations =
				process.value(QStringLiteral("operations")).toArray();
			const auto warnProcessField = [&](
				const QString & field,
				const QString & message
			)
			{
				logGlobal->warn(
					"HD mapping process.%s ignored in %s for %s: %s",
					field.toStdString(),
					mappingFile.toStdString(),
					sourceText.toStdString(),
					message.toStdString()
				);
			};
			bool flipX = false;
			if(process.contains(QStringLiteral("flipX")))
			{
				const QJsonValue value =
					process.value(QStringLiteral("flipX"));
				if(value.isBool())
					flipX = value.toBool();
				else
					warnProcessField(
						QStringLiteral("flipX"),
						QStringLiteral("expected a boolean")
					);
			}
			bool keepBlackBorder = false;
			if(process.contains(QStringLiteral("keepBlackBorder")))
			{
				const QJsonValue value =
					process.value(QStringLiteral("keepBlackBorder"));
				if(value.isBool())
					keepBlackBorder = value.toBool();
				else
					warnProcessField(
						QStringLiteral("keepBlackBorder"),
						QStringLiteral("expected a boolean")
					);
			}
			QString blackBorderMode;
			if(process.contains(QStringLiteral("blackBorderMode")))
			{
				const QJsonValue value =
					process.value(QStringLiteral("blackBorderMode"));
				if(value.isString())
				{
					const QString normalized =
						value.toString().trimmed().toLower();
					if(normalized == QStringLiteral("original")
						|| normalized == QStringLiteral("color"))
					{
						blackBorderMode = normalized;
					}
					else if(!normalized.isEmpty())
					{
						warnProcessField(
							QStringLiteral("blackBorderMode"),
							QStringLiteral("expected 'original' or 'color'")
						);
					}
				}
				else
				{
					warnProcessField(
						QStringLiteral("blackBorderMode"),
						QStringLiteral("expected a string")
					);
				}
			}
			QString blackBorderColor;
			if(process.contains(QStringLiteral("blackBorderColor")))
			{
				const QJsonValue value =
					process.value(QStringLiteral("blackBorderColor"));
				if(value.isString())
				{
					const QString candidate =
						value.toString().trimmed().toLower();
					if(candidate.size() == 7 && candidate.startsWith(QLatin1Char('#')))
						blackBorderColor = candidate;
					else if(!candidate.isEmpty())
						warnProcessField(
							QStringLiteral("blackBorderColor"),
							QStringLiteral("expected a #RRGGBB hex color")
						);
				}
				else
				{
					warnProcessField(
						QStringLiteral("blackBorderColor"),
						QStringLiteral("expected a string")
					);
				}
			}
			QString shadowMode;
			if(process.contains(QStringLiteral("shadowMode")))
			{
				const QJsonValue value =
					process.value(QStringLiteral("shadowMode"));
				if(value.isString())
				{
					const QString normalized =
						value.toString().trimmed().toLower();
					if(normalized == QStringLiteral("auto")
						|| normalized == QStringLiteral("guide")
						|| normalized == QStringLiteral("source")
						|| normalized == QStringLiteral("none"))
					{
						shadowMode = normalized;
					}
					else if(normalized == QStringLiteral("off"))
					{
						shadowMode.clear();
					}
					else if(!normalized.isEmpty())
					{
						warnProcessField(
							QStringLiteral("shadowMode"),
							QStringLiteral(
								"expected 'auto', 'guide', 'source', 'none', or 'off'"
							)
						);
					}
				}
				else if(!value.isNull())
				{
					warnProcessField(
						QStringLiteral("shadowMode"),
						QStringLiteral("expected a string")
					);
				}
			}
			QJsonObject flagportConfig;
			if(process.contains(QStringLiteral("flagport")))
			{
				const QJsonValue value = process.value(QStringLiteral("flagport"));
				if(value.isObject())
				{
					flagportConfig = value.toObject();
				}
				else if(!value.isNull())
				{
					warnProcessField(
						QStringLiteral("flagport"),
						QStringLiteral("expected an object")
					);
				}
			}
			std::optional<int> trimThreshold;
			if(process.contains(QStringLiteral("trim")))
			{
				const QJsonValue value =
					process.value(QStringLiteral("trim"));
				if(value.isBool() && !value.toBool())
				{
					trimThreshold.reset();
				}
				else if(value.isNull())
				{
					trimThreshold.reset();
				}
				else if(
					value.isDouble()
					&& value.toDouble() == static_cast<double>(value.toInt())
					&& value.toInt() >= 0
					&& value.toInt() <= 255
				)
				{
					trimThreshold = value.toInt();
				}
				else
				{
					warnProcessField(
						QStringLiteral("trim"),
						QStringLiteral("expected an integer between 0 and 255")
					);
				}
			}
			struct ProcessCrop
			{
				int x = 0;
				int y = 0;
				int width = 0;
				int height = 0;
				bool valid = false;
			};
			ProcessCrop crop;
			if(process.contains(QStringLiteral("crop")))
			{
				const QJsonValue value =
					process.value(QStringLiteral("crop"));
				const QJsonObject cropObject = value.toObject();
				const QJsonValue xValue = cropObject.value(QStringLiteral("x"));
				const QJsonValue yValue = cropObject.value(QStringLiteral("y"));
				const QJsonValue widthValue =
					cropObject.value(QStringLiteral("width"));
				const QJsonValue heightValue =
					cropObject.value(QStringLiteral("height"));
				const auto integerValue = [](const QJsonValue & field)
				{
					return field.isDouble()
						&& field.toDouble() == static_cast<double>(field.toInt());
				};
				const bool allowNegativeOrigin =
					configuredAlgorithm != QStringLiteral("special.crop-upscaled");
				if(
					!value.isObject()
					|| !integerValue(xValue)
					|| !integerValue(yValue)
					|| !integerValue(widthValue)
					|| !integerValue(heightValue)
					|| (!allowNegativeOrigin && (xValue.toInt() < 0 || yValue.toInt() < 0))
					|| widthValue.toInt() <= 0
					|| heightValue.toInt() <= 0
				)
				{
					warnProcessField(
						QStringLiteral("crop"),
						QStringLiteral(
							"expected integer x, y, width, height with "
							"non-negative origin and positive size"
						)
					);
				}
				else
				{
					crop = {
						xValue.toInt(),
						yValue.toInt(),
						widthValue.toInt(),
						heightValue.toInt(),
						true,
					};
				}
			}
			if(!crop.valid && process.contains(QStringLiteral("cropAnchor")))
			{
				const QString anchor = process
					.value(QStringLiteral("cropAnchor"))
					.toString()
					.trimmed()
					.toLower();
				QSize sourceSize;
				if(!frameSize(
					   source.resource,
					   source.groupIndex.value_or(0),
					   source.frameIndex.value_or(0),
					   sourceSize
				   ))
				{
					continue;
				}
				if(targetSize.width() > sourceSize.width()
					|| targetSize.height() > sourceSize.height())
				{
					continue;
				}
				int anchorX = 0;
				int anchorY = 0;
				if(anchor == QStringLiteral("right-center"))
				{
					anchorX = sourceSize.width() - targetSize.width();
					anchorY = (sourceSize.height() - targetSize.height()) / 2;
				}
				else if(anchor == QStringLiteral("center"))
				{
					anchorX = (sourceSize.width() - targetSize.width()) / 2;
					anchorY = (sourceSize.height() - targetSize.height()) / 2;
				}
				else if(anchor == QStringLiteral("top-left"))
				{
					anchorX = 0;
					anchorY = 0;
				}
				else
				{
					warnProcessField(
						QStringLiteral("cropAnchor"),
						QStringLiteral("expected 'right-center', 'center', or 'top-left'")
					);
					continue;
				}
				crop = {
					anchorX,
					anchorY,
					targetSize.width(),
					targetSize.height(),
					true,
				};
			}
			if(process.value(QStringLiteral("requireExactMatch")).toBool(false))
			{
				if(!crop.valid)
					continue;
				QImage sourceImage;
				HighResModGenerator::ResourceInfo sourceInfo;
				QImage targetImage;
				HighResModGenerator::ResourceInfo targetInfo;
				if(!HighResModGenerator::loadResourceFrame(
					   source.resource,
					   source.groupIndex,
					   source.frameIndex,
					   sourceImage,
					   sourceInfo
				   )
					|| !HighResModGenerator::loadResourceFrame(
						target.resource,
						target.groupIndex,
						target.frameIndex,
						targetImage,
						targetInfo
					)
					|| crop.x < 0
					|| crop.y < 0
					|| crop.x + crop.width > sourceImage.width()
					|| crop.y + crop.height > sourceImage.height())
				{
					continue;
				}
				const QImage croppedSource = sourceImage.copy(
					crop.x,
					crop.y,
					crop.width,
					crop.height
				);
				if(croppedSource.convertToFormat(QImage::Format_RGBA8888)
					!= targetImage.convertToFormat(QImage::Format_RGBA8888))
				{
					continue;
				}
			}
			QString maskPath;
			const bool usesManualMask =
				(!specializedAlgorithm
					|| configuredAlgorithm == QStringLiteral("special.foreground"))
				&& configuredCutout == QStringLiteral("MANUAL");
			if(usesManualMask)
			{
				const QString maskValue =
					masks.value(sourceText).toString();
				maskPath = QDir(mappingDirectory).absoluteFilePath(maskValue);
				if(maskValue.isEmpty() || !QFileInfo(maskPath).isFile())
				{
					logGlobal->warn(
						"HD manual mask is missing for %s in %s; "
						"the configuration entry was skipped",
						sourceText.toStdString(),
						mappingFile.toStdString()
					);
					continue;
				}
			}

			const QString groupId =
				QStringLiteral("configured:") + mappingName
				+ QLatin1Char(':') + QString::fromStdString(
					target.resource.getName()
				);
			const bool targetIsAnimation =
				target.resource.getType() == EResType::ANIMATION;
			const bool sourceIsAnimation =
				source.resource.getType() == EResType::ANIMATION;
			const QString configuredScope = process
				.value(QStringLiteral("scope"))
				.toString()
				.trimmed()
				.toLower();
			const bool resourceScope =
				configuredScope == QStringLiteral("resource")
				|| (!targetIsAnimation)
				|| (!target.groupIndex.has_value() || !target.frameIndex.has_value());
			HighResMappingDefinition definition;
			definition.id = (!resourceScope && targetIsAnimation)
				? groupId
					+ QLatin1Char(':') + QString::number(*target.groupIndex)
					+ QLatin1Char(':') + QString::number(*target.frameIndex)
				: groupId;
			definition.groupId = groupId;
			definition.target = target.resource;
			QString sourceRole = process
				.value(QStringLiteral("sourceRole"))
				.toString()
				.trimmed();
			if(sourceRole.isEmpty())
			{
				sourceRole =
					(configuredAlgorithm == QStringLiteral("special.crop-upscaled")
						|| configuredAlgorithm == QStringLiteral("special.menu-keying"))
						? QStringLiteral("base")
						: QStringLiteral("source");
			}
			definition.sources.push_back(HighResMappingSource{
				source.resource,
				sourceIsAnimation
					? HighResMvp::ManifestInputType::ANIMATION
					: HighResMvp::ManifestInputType::IMAGE,
				sourceRole.toStdString(),
				sourceIsAnimation ? source.groupIndex : std::nullopt,
				sourceIsAnimation ? source.frameIndex : std::nullopt,
				source.physicalPath,
				source.entry,
			});
			definition.mapping = baseMapping(
				definition.id,
				QString::fromStdString(target.resource.getName()),
				target.resource.getType(),
				configuredAlgorithm.isEmpty()
					? QStringLiteral("precomposed")
					: configuredAlgorithm
			);
			if(resourceScope)
			{
				definition.mapping.scope = "resource";
				definition.mapping.target.groupIndex.reset();
				definition.mapping.target.frameIndex.reset();
			}
			else if(targetIsAnimation)
			{
				definition.mapping.target.groupIndex = target.groupIndex;
				definition.mapping.target.frameIndex = target.frameIndex;
			}
			const QString configuredMode = process
				.value(QStringLiteral("mode"))
				.toString()
				.trimmed();
			if(!configuredMode.isEmpty())
				definition.mapping.mode = configuredMode.toStdString();

			const QJsonObject processMetadata =
				process.value(QStringLiteral("metadata")).toObject();
			QString rawBackground = process
				.value(QStringLiteral("background"))
				.toString()
				.trimmed();
			if(rawBackground.isEmpty())
			{
				rawBackground = processMetadata
					.value(QStringLiteral("backgroundMode"))
					.toString()
					.trimmed();
			}
			const QString backgroundMode = rawBackground.toLower();
			const bool usesCleanTargetBackground =
				!specializedAlgorithm
				&& (backgroundMode == QStringLiteral("clean-target")
					|| backgroundMode == QStringLiteral("target"));
			const bool usesResourceBackground =
				!specializedAlgorithm
				&& !rawBackground.isEmpty()
				&& !usesCleanTargetBackground;
			if(usesResourceBackground)
			{
				ConfigReference bgSource;
				if(!parseReference(rawBackground, bgSource)
					|| !resolveReference(bgSource))
				{
					logGlobal->warn(
						"HD mapping background resource is unavailable in %s: %s",
						mappingFile.toStdString(),
						rawBackground.toStdString()
					);
					continue;
				}
				resolvePhysicalReference(bgSource);
				const bool hasBgRole = std::any_of(
					definition.sources.begin(),
					definition.sources.end(),
					[](const HighResMappingSource & existing)
					{
						return existing.role == "background";
					}
				);
				if(!hasBgRole)
				{
					definition.sources.push_back(HighResMappingSource{
						bgSource.resource,
						bgSource.resource.getType() == EResType::ANIMATION
							? HighResMvp::ManifestInputType::ANIMATION
							: HighResMvp::ManifestInputType::IMAGE,
						"background",
						bgSource.groupIndex,
						bgSource.frameIndex,
						bgSource.physicalPath,
						bgSource.entry,
					});
				}
			}
			QJsonArray configuredPlacements =
				process.value(QStringLiteral("placements")).toArray();
			if(configuredPlacements.isEmpty())
			{
				configuredPlacements = processMetadata
					.value(QStringLiteral("placements"))
					.toArray();
			}
			struct ExtraForegroundLayer
			{
				std::string role;
				std::string maskRole;
			};
			std::vector<ExtraForegroundLayer> extraForegrounds;
			bool inputsAvailable = true;
			for(const QJsonValue & inputValue : configuredInputs)
			{
				const QJsonObject input = inputValue.toObject();
				const QString role = input
					.value(QStringLiteral("role"))
					.toString()
					.trimmed();
				const QString inputText = input
					.value(QStringLiteral("source"))
					.toString();
				ConfigReference extraSource;
				if(
					role.isEmpty()
					|| !parseReference(inputText, extraSource)
					|| !resolveReference(extraSource)
				)
				{
					logGlobal->warn(
						"HD mapping input is unavailable in %s: %s",
						mappingFile.toStdString(),
						inputText.toStdString()
					);
					inputsAvailable = false;
					break;
				}
				resolvePhysicalReference(extraSource);
				definition.sources.push_back(HighResMappingSource{
					extraSource.resource,
					extraSource.resource.getType() == EResType::ANIMATION
						? HighResMvp::ManifestInputType::ANIMATION
						: HighResMvp::ManifestInputType::IMAGE,
					role.toStdString(),
					extraSource.groupIndex,
					extraSource.frameIndex,
					extraSource.physicalPath,
					extraSource.entry,
				});
				std::string extraMaskRole;
				if(
					(!specializedAlgorithm
						|| configuredAlgorithm == QStringLiteral("special.foreground"))
					&& configuredCutout == QStringLiteral("MANUAL")
					&& role.startsWith(QStringLiteral("foreground"))
				)
				{
					const QString extraMaskValue =
						masks.value(inputText).toString();
					const QString extraMaskPath =
						QDir(mappingDirectory).absoluteFilePath(extraMaskValue);
					if(extraMaskValue.isEmpty() || !QFileInfo(extraMaskPath).isFile())
					{
						logGlobal->warn(
							"HD manual mask is missing for %s in %s; "
							"the configuration entry was skipped",
							inputText.toStdString(),
							mappingFile.toStdString()
						);
						inputsAvailable = false;
						break;
					}
					extraMaskRole = (
						QStringLiteral("mask")
						+ role.mid(QStringLiteral("foreground").size())
					).toStdString();
					HighResMappingSource extraMask;
					extraMask.resource = ResourcePath(
						QFileInfo(extraMaskPath).fileName().toStdString(),
						EResType::IMAGE
					);
					extraMask.type = HighResMvp::ManifestInputType::IMAGE;
					extraMask.role = extraMaskRole;
					extraMask.path = extraMaskPath;
					definition.sources.push_back(std::move(extraMask));
					++configuredMaskCount;
				}
				if(!specializedAlgorithm && role.startsWith(QStringLiteral("foreground")))
				{
					extraForegrounds.push_back({
						role.toStdString(),
						extraMaskRole,
					});
				}
			}
			if(!inputsAvailable)
				continue;

			struct NamedSourceInfo
			{
				std::string role;
				QString referenceText;
			};
			std::map<QString, NamedSourceInfo> namedSources;
			namedSources.emplace(
				QStringLiteral("main"),
				NamedSourceInfo{sourceRole.toStdString(), sourceText}
			);
			const auto registerNamedSource = [&](
				const QString & alias,
				const QString & refText
			) -> std::optional<NamedSourceInfo>
			{
				if(const auto existing = namedSources.find(alias);
					existing != namedSources.end())
				{
					return existing->second;
				}
				if(refText == sourceText)
				{
					NamedSourceInfo info{sourceRole.toStdString(), sourceText};
					namedSources.emplace(alias, info);
					return info;
				}
				ConfigReference ref;
				if(!parseReference(refText, ref) || !resolveReference(ref))
				{
					logGlobal->warn(
						"HD mapping source '%s' is unavailable in %s: %s",
						alias.toStdString(),
						mappingFile.toStdString(),
						refText.toStdString()
					);
					return std::nullopt;
				}
				resolvePhysicalReference(ref);
				const std::string role =
					(QStringLiteral("src:") + alias).toStdString();
				definition.sources.push_back(HighResMappingSource{
					ref.resource,
					ref.resource.getType() == EResType::ANIMATION
						? HighResMvp::ManifestInputType::ANIMATION
						: HighResMvp::ManifestInputType::IMAGE,
					role,
					ref.groupIndex,
					ref.frameIndex,
					ref.physicalPath,
					ref.entry,
				});
				NamedSourceInfo info{role, refText};
				namedSources.emplace(alias, info);
				return info;
			};
			bool sourcesAvailable = true;
			if(!specializedAlgorithm && process.value(QStringLiteral("sources")).isObject())
			{
				const QJsonObject sourcesObject =
					process.value(QStringLiteral("sources")).toObject();
				for(auto it = sourcesObject.begin(); it != sourcesObject.end(); ++it)
				{
					const QString alias = it.key().trimmed();
					const QString refText = it.value().toString().trimmed();
					if(alias.isEmpty() || refText.isEmpty())
						continue;
					if(!registerNamedSource(alias, refText))
					{
						sourcesAvailable = false;
						break;
					}
				}
			}
			if(!sourcesAvailable)
				continue;

			struct ParsedPartSpec
			{
				std::string sourceRole;
				QString sourceRef;
				QString cutout;
				std::string maskRole;
				ProcessCrop crop;
				std::optional<int> trim;
			};
			std::map<QString, ParsedPartSpec> parsedParts;
			const auto parseCropValue = [](const QJsonValue & value) -> ProcessCrop
			{
				if(!value.isObject())
					return {};
				const QJsonObject obj = value.toObject();
				const QJsonValue xv = obj.value(QStringLiteral("x"));
				const QJsonValue yv = obj.value(QStringLiteral("y"));
				const QJsonValue wv = obj.value(QStringLiteral("width"));
				const QJsonValue hv = obj.value(QStringLiteral("height"));
				if(!xv.isDouble() || !yv.isDouble()
					|| !wv.isDouble() || !hv.isDouble()
					|| wv.toDouble() <= 0.0 || hv.toDouble() <= 0.0)
					return {};
				return {
					static_cast<int>(std::lround(xv.toDouble())),
					static_cast<int>(std::lround(yv.toDouble())),
					std::max(1, static_cast<int>(std::lround(wv.toDouble()))),
					std::max(1, static_cast<int>(std::lround(hv.toDouble()))),
					true,
				};
			};
			bool partsAvailable = true;
			if(!specializedAlgorithm && process.value(QStringLiteral("parts")).isObject())
			{
				const QJsonObject partsObject =
					process.value(QStringLiteral("parts")).toObject();
				for(auto it = partsObject.begin(); it != partsObject.end(); ++it)
				{
					const QString partId = it.key().trimmed();
					if(partId.isEmpty() || !it.value().isObject())
						continue;
					const QJsonObject partObj = it.value().toObject();
					const QString srcKey = partObj
						.value(QStringLiteral("source"))
						.toString(QStringLiteral("main"))
						.trimmed();
					std::optional<NamedSourceInfo> srcInfo;
					if(const auto found = namedSources.find(srcKey);
						found != namedSources.end())
					{
						srcInfo = found->second;
					}
					else
					{
						srcInfo = registerNamedSource(
							QStringLiteral("part_") + partId,
							srcKey
						);
					}
					if(!srcInfo)
					{
						partsAvailable = false;
						break;
					}
					ParsedPartSpec spec;
					spec.sourceRole = srcInfo->role;
					spec.sourceRef = srcInfo->referenceText;
					spec.cutout = partObj
						.value(QStringLiteral("cutout"))
						.toString(configuredCutout)
						.trimmed()
						.toUpper();
					spec.crop = parseCropValue(partObj.value(QStringLiteral("crop")));
					spec.trim = trimThreshold;
					if(partObj.contains(QStringLiteral("trim")))
					{
						const QJsonValue tv = partObj.value(QStringLiteral("trim"));
						if(tv.isNull() || (tv.isBool() && !tv.toBool()))
							spec.trim.reset();
						else if(tv.isDouble()
							&& tv.toInt() >= 0 && tv.toInt() <= 255)
							spec.trim = tv.toInt();
					}
					if(spec.cutout == QStringLiteral("MANUAL"))
					{
						QString partMaskValue = partObj
							.value(QStringLiteral("mask"))
							.toString()
							.trimmed();
						if(partMaskValue.isEmpty())
							partMaskValue = masks.value(spec.sourceRef).toString();
						const QString partMaskPath =
							QDir(mappingDirectory).absoluteFilePath(partMaskValue);
						if(partMaskValue.isEmpty() || !QFileInfo(partMaskPath).isFile())
						{
							logGlobal->warn(
								"HD manual mask is missing for part '%s' in %s",
								partId.toStdString(),
								mappingFile.toStdString()
							);
							partsAvailable = false;
							break;
						}
						spec.maskRole =
							(QStringLiteral("mask:part:") + partId).toStdString();
						HighResMappingSource partMask;
						partMask.resource = ResourcePath(
							QFileInfo(partMaskPath).fileName().toStdString(),
							EResType::IMAGE
						);
						partMask.type = HighResMvp::ManifestInputType::IMAGE;
						partMask.role = spec.maskRole;
						partMask.path = partMaskPath;
						definition.sources.push_back(std::move(partMask));
						++configuredMaskCount;
					}
					parsedParts.emplace(partId, std::move(spec));
				}
			}
			if(!partsAvailable)
				continue;

			const QJsonValue canvasValue =
				process.value(QStringLiteral("canvas"));
			std::optional<HighResMvp::ManifestCanvas> configuredCanvas;
			if(canvasValue.isObject())
			{
				const QJsonObject canvas = canvasValue.toObject();
				const int width = canvas.value(QStringLiteral("width")).toInt();
				const int height = canvas.value(QStringLiteral("height")).toInt();
				if(width > 0 && height > 0)
				{
					configuredCanvas = HighResMvp::ManifestCanvas{
						static_cast<uint32_t>(width),
						static_cast<uint32_t>(height),
						canvas.value(QStringLiteral("left")).toInt(),
						canvas.value(QStringLiteral("top")).toInt(),
					};
				}
			}
			const bool targetCanvas = canvasValue
				.toString()
				.compare(QStringLiteral("target"), Qt::CaseInsensitive) == 0;
			QString targetRole = process
				.value(QStringLiteral("targetRole"))
				.toString()
				.trimmed();
			if(usesCleanTargetBackground && targetRole.isEmpty())
				targetRole = QStringLiteral("background");
			if(configuredAlgorithm == QStringLiteral("special.flagport") && targetRole.isEmpty())
				targetRole = QStringLiteral("guide");
			if((specializedAlgorithm || usesCleanTargetBackground) && !targetRole.isEmpty())
			{
				definition.sources.push_back(HighResMappingSource{
					target.resource,
					target.resource.getType() == EResType::ANIMATION
						? HighResMvp::ManifestInputType::ANIMATION
						: HighResMvp::ManifestInputType::IMAGE,
					targetRole.toStdString(),
					target.groupIndex,
					target.frameIndex,
					{},
					{},
				});
			}
			QString blackBorderTargetRole;
			if(keepBlackBorder)
			{
				blackBorderTargetRole = targetRole;
				if(blackBorderTargetRole.isEmpty())
				{
					blackBorderTargetRole = QStringLiteral("black-border-target");
					const std::string roleStd = blackBorderTargetRole.toStdString();
					const bool roleExists = std::any_of(
						definition.sources.begin(),
						definition.sources.end(),
						[&roleStd](const HighResMappingSource & existing)
						{
							return existing.role == roleStd;
						}
					);
					if(!roleExists)
					{
						definition.sources.push_back(HighResMappingSource{
							target.resource,
							targetIsAnimation
								? HighResMvp::ManifestInputType::ANIMATION
								: HighResMvp::ManifestInputType::IMAGE,
							roleStd,
							targetIsAnimation ? target.groupIndex : std::nullopt,
							targetIsAnimation ? target.frameIndex : std::nullopt,
							{},
							{},
						});
					}
				}
			}
			const bool stripH3Shadow =
				!specializedAlgorithm
				&& (shadowMode == QStringLiteral("auto")
					|| shadowMode == QStringLiteral("guide")
					|| shadowMode == QStringLiteral("none"));
			const bool compositeH3Shadow =
				!specializedAlgorithm
				&& (shadowMode == QStringLiteral("auto")
					|| shadowMode == QStringLiteral("guide"));
			QString shadowGuideRole;
			if(compositeH3Shadow)
			{
				shadowGuideRole = !targetRole.isEmpty()
					? targetRole
					: (!blackBorderTargetRole.isEmpty()
						? blackBorderTargetRole
						: QStringLiteral("shadow-guide"));
				const std::string roleStd = shadowGuideRole.toStdString();
				const bool roleExists = std::any_of(
					definition.sources.begin(),
					definition.sources.end(),
					[&roleStd](const HighResMappingSource & existing)
					{
						return existing.role == roleStd;
					}
				);
				if(!roleExists)
				{
					definition.sources.push_back(HighResMappingSource{
						target.resource,
						targetIsAnimation
							? HighResMvp::ManifestInputType::ANIMATION
							: HighResMvp::ManifestInputType::IMAGE,
						roleStd,
						targetIsAnimation ? target.groupIndex : std::nullopt,
						targetIsAnimation ? target.frameIndex : std::nullopt,
						{},
						{},
					});
				}
			}
			const bool isPrecomposedGeneric =
				!specializedAlgorithm
				&& (configuredAlgorithm.isEmpty()
					|| configuredAlgorithm == QStringLiteral("precomposed"));
			if(
				configuredCanvas.has_value()
				|| (!resourceScope && specializedAlgorithm)
				|| (configuredAlgorithm == QStringLiteral("special.crop-upscaled"))
				|| (!isPrecomposedGeneric
					&& (targetCanvas || !configuredOperations.isEmpty()))
			)
			{
				definition.mapping.target.canvas = configuredCanvas.value_or(
					HighResMvp::ManifestCanvas{
						static_cast<uint32_t>(targetSize.width()),
						static_cast<uint32_t>(targetSize.height()),
						0,
						0,
					}
				);
			}

			if(configuredAlgorithm == QStringLiteral("special.crop-upscaled"))
			{
				if(crop.valid)
				{
					HighResMvp::ManifestMappingOperation cropOperation;
					cropOperation.type = "crop-upscaled";
					cropOperation.input = sourceRole.toStdString();
					cropOperation.x = crop.x;
					cropOperation.y = crop.y;
					cropOperation.width = crop.width;
					cropOperation.height = crop.height;
					definition.mapping.operations.push_back(
						std::move(cropOperation)
					);
				}
			}

			std::string finalCompositeRole;
			if(
				(!specializedAlgorithm
					|| configuredAlgorithm == QStringLiteral("special.crop-upscaled")
					|| configuredAlgorithm == QStringLiteral("special.foreground")
					|| configuredAlgorithm == QStringLiteral("special.menu-keying"))
				&& !configuredOperations.isEmpty()
			)
			{
				if(!specializedAlgorithm)
				{
					if(crop.valid)
					{
						HighResMvp::ManifestMappingOperation cropOperation;
						cropOperation.type = "crop";
						cropOperation.input = sourceRole.toStdString();
						cropOperation.x = crop.x;
						cropOperation.y = crop.y;
						cropOperation.width = crop.width;
						cropOperation.height = crop.height;
						definition.mapping.operations.push_back(
							std::move(cropOperation)
						);
					}
					else if(trimThreshold)
					{
						HighResMvp::ManifestMappingOperation trimOperation;
						trimOperation.type = "trim";
						trimOperation.input = sourceRole.toStdString();
						trimOperation.threshold = *trimThreshold;
						definition.mapping.operations.push_back(
							std::move(trimOperation)
						);
					}
				}
				for(const QJsonValue & operationValue : configuredOperations)
				{
					HighResMvp::ManifestMappingOperation operation =
						mappingOperationFromJson(operationValue.toObject());
					if(!operation.type.empty())
						definition.mapping.operations.push_back(std::move(operation));
				}
			}
			else if(!specializedAlgorithm)
			{
				if(configuredCutout == QStringLiteral("MANUAL"))
				{
					HighResMappingSource mask;
					mask.resource = ResourcePath(
						QFileInfo(maskPath).fileName().toStdString(),
						EResType::IMAGE
					);
					mask.type = HighResMvp::ManifestInputType::IMAGE;
					mask.role = "mask";
					mask.path = maskPath;
					definition.sources.push_back(std::move(mask));
					++configuredMaskCount;
				}

				const auto appendForegroundOps = [&](
					const std::string & fgRole,
					const std::string & fgMaskRole,
					bool primaryLayer,
					int boxX,
					int boxY,
					int boxW,
					int boxH,
					const std::string & backgroundRole
				)
				{
					if(primaryLayer && stripH3Shadow)
					{
						HighResMvp::ManifestMappingOperation stripShadowOp;
						stripShadowOp.type = "strip-h3-shadow";
						stripShadowOp.input = fgRole;
						definition.mapping.operations.push_back(
							std::move(stripShadowOp)
						);
					}
					if(isPrecomposedGeneric)
					{
						HighResMvp::ManifestMappingOperation upscaleOp;
						upscaleOp.type = "upscale";
						upscaleOp.input = fgRole;
						definition.mapping.operations.push_back(std::move(upscaleOp));
					}
					if(configuredCutout == QStringLiteral("AUTO"))
					{
						HighResMvp::ManifestMappingOperation cutoutOp;
						cutoutOp.type = "cutout";
						cutoutOp.input = fgRole;
						definition.mapping.operations.push_back(std::move(cutoutOp));
					}
					else if(configuredCutout == QStringLiteral("MANUAL")
						&& !fgMaskRole.empty())
					{
						HighResMvp::ManifestMappingOperation applyMask;
						applyMask.type = "mask";
						applyMask.input = fgRole;
						applyMask.guide = fgMaskRole;
						definition.mapping.operations.push_back(std::move(applyMask));
					}
					if(primaryLayer && crop.valid)
					{
						HighResMvp::ManifestMappingOperation cropOperation;
						cropOperation.type = "crop";
						cropOperation.input = fgRole;
						cropOperation.x = crop.x;
						cropOperation.y = crop.y;
						cropOperation.width = crop.width;
						cropOperation.height = crop.height;
						definition.mapping.operations.push_back(
							std::move(cropOperation)
						);
					}
					else if(trimThreshold)
					{
						HighResMvp::ManifestMappingOperation trimOperation;
						trimOperation.type = "trim";
						trimOperation.input = fgRole;
						trimOperation.threshold = *trimThreshold;
						definition.mapping.operations.push_back(
							std::move(trimOperation)
						);
					}
					HighResMvp::ManifestMappingOperation fitOperation;
					fitOperation.type = "fit";
					fitOperation.input = fgRole;
					fitOperation.fit =
						(primaryLayer
							&& crop.valid
							&& backgroundRole.empty()
							&& !entryHasExplicitFit)
							? std::string("stretch")
							: fit;
					fitOperation.width = boxW;
					fitOperation.height = boxH;
					fitOperation.scaleWithOutput = isPrecomposedGeneric;
					definition.mapping.operations.push_back(std::move(fitOperation));
					if(primaryLayer && flipX)
					{
						HighResMvp::ManifestMappingOperation flipOperation;
						flipOperation.type = "flip";
						flipOperation.input = fgRole;
						flipOperation.horizontal = true;
						definition.mapping.operations.push_back(
							std::move(flipOperation)
						);
					}
					if(!backgroundRole.empty())
					{
						HighResMvp::ManifestMappingOperation compositeOp;
						compositeOp.type = "composite";
						compositeOp.input = fgRole;
						compositeOp.guide = backgroundRole;
						compositeOp.left = boxX;
						compositeOp.top = boxY;
						compositeOp.scaleWithOutput = isPrecomposedGeneric;
						definition.mapping.operations.push_back(
							std::move(compositeOp)
						);
					}
				};

				const bool useCompositePlacements =
					usesCleanTargetBackground
					|| usesResourceBackground
					|| !configuredPlacements.isEmpty();
				if(useCompositePlacements)
				{
					std::string bgRole;
					if(usesCleanTargetBackground)
					{
						bgRole = targetRole.toStdString();
						HighResMvp::ManifestMappingOperation cleanOp;
						cleanOp.type = "clean-background";
						cleanOp.input = bgRole;
						definition.mapping.operations.push_back(std::move(cleanOp));
						if(isPrecomposedGeneric)
						{
							HighResMvp::ManifestMappingOperation upscaleBg;
							upscaleBg.type = "upscale";
							upscaleBg.input = bgRole;
							definition.mapping.operations.push_back(
								std::move(upscaleBg)
							);
						}
						HighResMvp::ManifestMappingOperation resizeBg;
						resizeBg.type = "resize";
						resizeBg.input = bgRole;
						resizeBg.width = targetSize.width();
						resizeBg.height = targetSize.height();
						resizeBg.scaleWithOutput = isPrecomposedGeneric;
						definition.mapping.operations.push_back(std::move(resizeBg));
					}
					else if(usesResourceBackground)
					{
						bgRole = "background";
						if(isPrecomposedGeneric)
						{
							HighResMvp::ManifestMappingOperation upscaleBg;
							upscaleBg.type = "upscale";
							upscaleBg.input = bgRole;
							definition.mapping.operations.push_back(
								std::move(upscaleBg)
							);
						}
						HighResMvp::ManifestMappingOperation fitBg;
						fitBg.type = "fit";
						fitBg.input = bgRole;
						fitBg.fit = "cover";
						fitBg.width = targetSize.width();
						fitBg.height = targetSize.height();
						fitBg.scaleWithOutput = isPrecomposedGeneric;
						definition.mapping.operations.push_back(std::move(fitBg));
					}
					else
					{
						bgRole = "canvas";
						HighResMvp::ManifestMappingOperation blankBg;
						blankBg.type = "blank";
						blankBg.output = bgRole;
						blankBg.width = targetSize.width();
						blankBg.height = targetSize.height();
						blankBg.scaleWithOutput = isPrecomposedGeneric;
						definition.mapping.operations.push_back(std::move(blankBg));
					}
					finalCompositeRole = bgRole;

					std::map<std::string, std::string> preparedPartLayers;
					const auto ensurePreparedPart = [&](
						const std::string & cacheKey,
						const std::string & rawRole,
						const std::string & partMaskRole,
						const QString & partCutout,
						const ProcessCrop & partCrop,
						const std::optional<int> & partTrim
					) -> std::string
					{
						if(const auto existing = preparedPartLayers.find(cacheKey);
							existing != preparedPartLayers.end())
						{
							return existing->second;
						}
						const std::string outLayer = "part:" + cacheKey;
						std::string cur = rawRole;
						if(stripH3Shadow && rawRole == sourceRole.toStdString())
						{
							HighResMvp::ManifestMappingOperation stripShadowOp;
							stripShadowOp.type = "strip-h3-shadow";
							stripShadowOp.input = cur;
							stripShadowOp.output = outLayer;
							definition.mapping.operations.push_back(
								std::move(stripShadowOp)
							);
							cur = outLayer;
						}
						if(isPrecomposedGeneric)
						{
							HighResMvp::ManifestMappingOperation upscaleOp;
							upscaleOp.type = "upscale";
							upscaleOp.input = cur;
							upscaleOp.output = outLayer;
							definition.mapping.operations.push_back(std::move(upscaleOp));
							cur = outLayer;
						}
						if(partCutout == QStringLiteral("AUTO"))
						{
							HighResMvp::ManifestMappingOperation cutoutOp;
							cutoutOp.type = "cutout";
							cutoutOp.input = cur;
							cutoutOp.output = outLayer;
							definition.mapping.operations.push_back(std::move(cutoutOp));
							cur = outLayer;
						}
						else if(partCutout == QStringLiteral("MANUAL")
							&& !partMaskRole.empty())
						{
							HighResMvp::ManifestMappingOperation applyMask;
							applyMask.type = "mask";
							applyMask.input = cur;
							applyMask.output = outLayer;
							applyMask.guide = partMaskRole;
							definition.mapping.operations.push_back(std::move(applyMask));
							cur = outLayer;
						}
						if(partCrop.valid)
						{
							HighResMvp::ManifestMappingOperation cropOp;
							cropOp.type = "crop";
							cropOp.input = cur;
							cropOp.output = outLayer;
							cropOp.x = partCrop.x;
							cropOp.y = partCrop.y;
							cropOp.width = partCrop.width;
							cropOp.height = partCrop.height;
							definition.mapping.operations.push_back(std::move(cropOp));
							cur = outLayer;
						}
						else if(partTrim)
						{
							HighResMvp::ManifestMappingOperation trimOp;
							trimOp.type = "trim";
							trimOp.input = cur;
							trimOp.output = outLayer;
							trimOp.threshold = *partTrim;
							definition.mapping.operations.push_back(std::move(trimOp));
							cur = outLayer;
						}
						preparedPartLayers.emplace(cacheKey, cur);
						return cur;
					};

					const size_t placementCount = configuredPlacements.isEmpty()
						? (1 + extraForegrounds.size())
						: static_cast<size_t>(configuredPlacements.size());

					for(size_t placementIndex = 0; placementIndex < placementCount; ++placementIndex)
					{
						const QJsonObject box =
							static_cast<int>(placementIndex) < configuredPlacements.size()
								? configuredPlacements.at(static_cast<int>(placementIndex)).toObject()
								: QJsonObject{};
						double boxX = 0.0;
						double boxY = 0.0;
						double boxW = static_cast<double>(targetSize.width());
						double boxH = static_cast<double>(targetSize.height());
						const double pw = box.value(QStringLiteral("width")).toDouble(0.0);
						const double ph = box.value(QStringLiteral("height")).toDouble(0.0);
						if(std::isfinite(pw) && std::isfinite(ph) && pw > 0.0 && ph > 0.0)
						{
							const double px = box.value(QStringLiteral("x")).toDouble(0.0);
							const double py = box.value(QStringLiteral("y")).toDouble(0.0);
							boxX = std::isfinite(px) ? px : 0.0;
							boxY = std::isfinite(py) ? py : 0.0;
							boxW = pw;
							boxH = ph;
						}

						std::string partLayer;
						const QString requestedPart =
							box.value(QStringLiteral("part")).toString().trimmed();
						const QString requestedSource =
							box.value(QStringLiteral("source")).toString().trimmed();
						if(!requestedPart.isEmpty())
						{
							if(const auto partIt = parsedParts.find(requestedPart);
								partIt != parsedParts.end())
							{
								const ParsedPartSpec & spec = partIt->second;
								partLayer = ensurePreparedPart(
									"named:" + requestedPart.toStdString(),
									spec.sourceRole,
									spec.maskRole,
									spec.cutout,
									spec.crop,
									spec.trim
								);
							}
						}
						if(partLayer.empty() && !requestedSource.isEmpty())
						{
							std::optional<NamedSourceInfo> srcInfo;
							if(const auto srcIt = namedSources.find(requestedSource);
								srcIt != namedSources.end())
							{
								srcInfo = srcIt->second;
							}
							else
							{
								srcInfo = registerNamedSource(
									QStringLiteral("placement_") + QString::number(placementIndex),
									requestedSource
								);
							}
							if(srcInfo)
							{
								partLayer = ensurePreparedPart(
									"src:" + srcInfo->role,
									srcInfo->role,
									srcInfo->role == sourceRole.toStdString()
										&& configuredCutout == QStringLiteral("MANUAL")
										? std::string("mask")
										: std::string{},
									configuredCutout,
									ProcessCrop{},
									trimThreshold
								);
							}
						}
						if(partLayer.empty()
							&& placementIndex >= 1
							&& (placementIndex - 1) < extraForegrounds.size())
						{
							const ExtraForegroundLayer & extra =
								extraForegrounds.at(placementIndex - 1);
							partLayer = ensurePreparedPart(
								"legacy:" + extra.role,
								extra.role,
								extra.maskRole,
								configuredCutout,
								ProcessCrop{},
								trimThreshold
							);
						}
						if(partLayer.empty())
						{
							partLayer = ensurePreparedPart(
								"main",
								sourceRole.toStdString(),
								configuredCutout == QStringLiteral("MANUAL")
									? std::string("mask")
									: std::string{},
								configuredCutout,
								crop,
								trimThreshold
							);
						}

						const std::string pLayer =
							"placement:" + std::to_string(placementIndex);
						std::string cur = partLayer;
						const ProcessCrop placementCrop =
							parseCropValue(box.value(QStringLiteral("crop")));
						if(placementCrop.valid)
						{
							HighResMvp::ManifestMappingOperation cropOp;
							cropOp.type = "crop";
							cropOp.input = cur;
							cropOp.output = pLayer;
							cropOp.x = placementCrop.x;
							cropOp.y = placementCrop.y;
							cropOp.width = placementCrop.width;
							cropOp.height = placementCrop.height;
							definition.mapping.operations.push_back(std::move(cropOp));
							cur = pLayer;
						}

						const QString rawPlacementFit =
							box.value(QStringLiteral("fit")).toString().trimmed();
						const std::string placementFit = rawPlacementFit.isEmpty()
							? fit
							: normalizedFit(rawPlacementFit);
						HighResMvp::ManifestMappingOperation fitOp;
						fitOp.type = "fit";
						fitOp.input = cur;
						fitOp.output = pLayer;
						fitOp.fit = placementFit;
						fitOp.width = boxW;
						fitOp.height = boxH;
						fitOp.scaleWithOutput = isPrecomposedGeneric;
						definition.mapping.operations.push_back(std::move(fitOp));
						cur = pLayer;

						const bool placementFlipX = box.contains(QStringLiteral("flipX"))
							? box.value(QStringLiteral("flipX")).toBool(false)
							: (placementIndex == 0 && flipX);
						const bool placementFlipY =
							box.value(QStringLiteral("flipY")).toBool(false);
						if(placementFlipX || placementFlipY)
						{
							HighResMvp::ManifestMappingOperation flipOp;
							flipOp.type = "flip";
							flipOp.input = cur;
							flipOp.output = pLayer;
							flipOp.horizontal = placementFlipX;
							flipOp.vertical = placementFlipY;
							definition.mapping.operations.push_back(std::move(flipOp));
						}

						const double placementRotate =
							box.value(QStringLiteral("rotate")).toDouble(0.0);
						const bool rotated =
							std::isfinite(placementRotate)
							&& std::abs(placementRotate) > 1e-4;
						if(rotated)
						{
							HighResMvp::ManifestMappingOperation rotateOp;
							rotateOp.type = "rotate";
							rotateOp.input = cur;
							rotateOp.output = pLayer;
							rotateOp.angle = placementRotate;
							definition.mapping.operations.push_back(std::move(rotateOp));
						}

						double placementOpacity =
							box.value(QStringLiteral("opacity")).toDouble(1.0);
						if(!std::isfinite(placementOpacity))
							placementOpacity = 1.0;
						placementOpacity = std::clamp(placementOpacity, 0.0, 1.0);

						HighResMvp::ManifestMappingOperation compositeOp;
						compositeOp.type = "composite";
						compositeOp.input = cur;
						compositeOp.guide = bgRole;
						compositeOp.left = boxX;
						compositeOp.top = boxY;
						if(rotated)
						{
							compositeOp.width = boxW;
							compositeOp.height = boxH;
							compositeOp.anchor = "box-center";
						}
						compositeOp.opacity = placementOpacity;
						compositeOp.scaleWithOutput = isPrecomposedGeneric;
						definition.mapping.operations.push_back(
							std::move(compositeOp)
						);
					}
				}
				else
				{
					appendForegroundOps(
						sourceRole.toStdString(),
						configuredCutout == QStringLiteral("MANUAL")
							? std::string("mask")
							: std::string{},
						true,
						0,
						0,
						targetSize.width(),
						targetSize.height(),
						{}
					);
				}
			}
			if(
				configuredAlgorithm == QStringLiteral("special.foreground")
				&& configuredCutout == QStringLiteral("MANUAL")
			)
			{
				HighResMappingSource mask;
				mask.resource = ResourcePath(
					QFileInfo(maskPath).fileName().toStdString(),
					EResType::IMAGE
				);
				mask.type = HighResMvp::ManifestInputType::IMAGE;
				mask.role = "mask";
				mask.path = maskPath;
				definition.sources.push_back(std::move(mask));
				++configuredMaskCount;
			}
			if(!specializedAlgorithm && !configuredOperations.isEmpty() && flipX)
			{
				HighResMvp::ManifestMappingOperation flipOperation;
				flipOperation.type = "flip";
				flipOperation.input = sourceRole.toStdString();
				flipOperation.horizontal = true;
				definition.mapping.operations.push_back(
					std::move(flipOperation)
				);
			}
			if(!specializedAlgorithm && compositeH3Shadow)
			{
				HighResMvp::ManifestMappingOperation shadowOperation;
				shadowOperation.type = "composite-h3-shadow";
				shadowOperation.input = configuredOperations.isEmpty()
					? (!finalCompositeRole.empty()
						? finalCompositeRole
						: sourceRole.toStdString())
					: std::string{};
				shadowOperation.guide = shadowGuideRole.toStdString();
				shadowOperation.mode = shadowMode.toStdString();
				definition.mapping.operations.push_back(
					std::move(shadowOperation)
				);
			}
			if(!specializedAlgorithm && keepBlackBorder)
			{
				HighResMvp::ManifestMappingOperation borderOperation;
				borderOperation.type = "keep-black-border";
				borderOperation.input = configuredOperations.isEmpty()
					? (!finalCompositeRole.empty()
						? finalCompositeRole
						: sourceRole.toStdString())
					: std::string{};
				borderOperation.guide = blackBorderTargetRole.toStdString();
				if(!blackBorderMode.isEmpty())
					borderOperation.mode = blackBorderMode.toStdString();
				if(!blackBorderColor.isEmpty())
					borderOperation.color = blackBorderColor.toStdString();
				definition.mapping.operations.push_back(
					std::move(borderOperation)
				);
			}
			if(!specializedAlgorithm && definition.sources.size() > 1)
				definition.mapping.mode = "compose";

			if(configuredAlgorithm == QStringLiteral("special.crop-upscaled"))
			{
				const bool hasCropOperation = std::any_of(
					definition.mapping.operations.begin(),
					definition.mapping.operations.end(),
					[](const HighResMvp::ManifestMappingOperation & operation)
					{
						return operation.type == "crop-upscaled"
							&& operation.width > 0
							&& operation.height > 0;
					}
				);
				if(!hasCropOperation)
				{
					warnProcessField(
						QStringLiteral("crop"),
						QStringLiteral(
							"special.crop-upscaled requires valid crop coordinates"
						)
					);
					continue;
				}
			}

			QJsonObject metadata{
				{"mappingType", "configured"},
				{"mappingFile", QDir::fromNativeSeparators(mappingFile)},
				{"algorithm", configuredAlgorithm},
				{"targetResource", QString::fromStdString(
					target.resource.getName()
				)},
				{"sourceResource", QString::fromStdString(
					source.resource.getName()
				)},
				{"fit", QString::fromStdString(fit)},
				{"cutout", configuredCutout},
			};
			if(target.frameIndex.has_value())
				metadata["targetFrame"] = static_cast<qint64>(*target.frameIndex);
			if(source.frameIndex.has_value())
				metadata["sourceFrame"] = static_cast<qint64>(*source.frameIndex);
			if(flipX)
				metadata["flipX"] = true;
			if(keepBlackBorder)
			{
				metadata["keepBlackBorder"] = true;
				metadata["blackBorderTargetRole"] = blackBorderTargetRole;
				if(!blackBorderMode.isEmpty())
					metadata["blackBorderMode"] = blackBorderMode;
				if(!blackBorderColor.isEmpty())
					metadata["blackBorderColor"] = blackBorderColor;
			}
			if(!shadowMode.isEmpty())
				metadata["shadowMode"] = shadowMode;
			if(!flagportConfig.isEmpty())
				metadata["flagport"] = flagportConfig;
			if(trimThreshold && !crop.valid)
				metadata["trim"] = *trimThreshold;
			if(crop.valid)
			{
				metadata["crop"] = QJsonObject{
					{"x", crop.x},
					{"y", crop.y},
					{"width", crop.width},
					{"height", crop.height},
				};
			}
			const QJsonObject configuredMetadata =
				process.value(QStringLiteral("metadata")).toObject();
			for(auto it = configuredMetadata.begin();
				it != configuredMetadata.end();
				++it)
			{
				metadata[it.key()] = it.value();
			}
			definition.mapping.metadataJson = metadataJson(metadata);

			HighResMappingGroup & group =
				configuredGroups[resourceMatchName(target.resource)];
			if(group.id.isEmpty())
			{
				group.id = groupId;
				group.category = QObject::tr("Configured mappings");
				group.title = mappingName;
				group.target = QString::fromStdString(
					target.resource.getName()
				);
				group.source = QString::fromStdString(
					source.resource.getName()
				);
				group.status = QObject::tr("Loaded from MAPPING.JSON");
				group.required = true;
				group.selected = true;
			}
			++configuredCount;
			group.mappings.push_back(std::move(definition));
		}

		for(auto & [targetName, configured] : configuredGroups)
		{
			HighResMappingGroup * existing = nullptr;
			for(HighResMappingGroup & group : mappingGroups)
			{
				const auto found = std::find_if(
					group.mappings.begin(),
					group.mappings.end(),
					[&targetName](const HighResMappingDefinition & mapping)
					{
						return resourceMatchName(mapping.target) == targetName;
					}
				);
				if(found != group.mappings.end())
				{
					existing = &group;
					break;
				}
			}

			if(existing == nullptr)
			{
				configured.ruleCount = configured.mappings.size();
				mappingGroups.push_back(std::move(configured));
				continue;
			}

			for(const HighResMappingDefinition & replacement :
				configured.mappings)
			{
				existing->mappings.erase(
					std::remove_if(
						existing->mappings.begin(),
						existing->mappings.end(),
						[
							&targetName,
							&replacement
						](const HighResMappingDefinition & mapping)
						{
							return resourceMatchName(mapping.target)
									== targetName
								&& mapping.mapping.target.groupIndex
									== replacement.mapping.target.groupIndex
								&& mapping.mapping.target.frameIndex
									== replacement.mapping.target.frameIndex;
						}
					),
					existing->mappings.end()
				);
			}
			existing->mappings.insert(
				existing->mappings.end(),
				std::make_move_iterator(configured.mappings.begin()),
				std::make_move_iterator(configured.mappings.end())
			);
			existing->ruleCount = existing->mappings.size();
			existing->required = true;
			existing->selected = true;
			existing->status = configured.status;
		}
		logGlobal->debug(
			"HD configured mapping file %s: entries=%d elapsed=%lld ms",
			mappingFile.toStdString(),
			static_cast<int>(configuredCount - configuredBefore),
			fileTimer.elapsed()
		);
	}

	const auto frameSizeHelper = [](
		const ResourcePath & resource,
		size_t groupIndex,
		size_t frameIndex,
		QSize & size
	)
	{
		QImage image;
		HighResModGenerator::ResourceInfo info;
		if(!HighResModGenerator::loadResourceFrame(
			resource,
			groupIndex,
			frameIndex,
			image,
			info
		)
			|| image.isNull()
			|| image.width() <= 0
			|| image.height() <= 0)
		{
			return false;
		}
		size = image.size();
		return true;
	};

	for(const QString & processFile : imageProcessFiles)
	{
		QJsonObject document;
		QString readError;
		if(!readJsonObject(processFile, document, readError))
		{
			logGlobal->warn(
				"HD image process configuration skipped: %s",
				readError.toStdString()
			);
			continue;
		}
		const QFileInfo fileInfo(processFile);
		const QString presetName = document.value(QStringLiteral("name"))
			.toString()
			.trimmed()
			.isEmpty()
			? fileInfo.completeBaseName()
			: document.value(QStringLiteral("name")).toString().trimmed();
		const QJsonArray items = document.value(QStringLiteral("items")).toArray();
		std::map<std::string, HighResMappingGroup> processGroups;
		int itemIndex = 0;
		for(const QJsonValue & itemValue : items)
		{
			++itemIndex;
			const QJsonObject item = itemValue.toObject();
			if(item.value(QStringLiteral("enabled")).toBool(true) == false)
				continue;
			const QString sourceText = item.value(QStringLiteral("source")).toString().trimmed();
			const QString rawTargetText = item.value(QStringLiteral("target")).toString().trimmed();
			const QString targetText = rawTargetText.isEmpty() ? sourceText : rawTargetText;
			if(sourceText.isEmpty() || targetText.isEmpty())
				continue;
			ConfigReference source;
			ConfigReference target;
			if(!parseReference(sourceText, source)
				|| !parseReference(targetText, target)
				|| !resolveReference(source)
				|| !resolveReference(target))
			{
				logGlobal->warn(
					"HD image process item skipped in %s: %s -> %s",
					processFile.toStdString(),
					sourceText.toStdString(),
					targetText.toStdString()
				);
				continue;
			}
			resolvePhysicalReference(source);
			resolvePhysicalReference(target);

			const QJsonArray rawOps = item.value(QStringLiteral("operations")).toArray();
			QVector<QJsonObject> enabledOps;
			for(const QJsonValue & opVal : rawOps)
			{
				if(!opVal.isObject())
					continue;
				const QJsonObject opObj = opVal.toObject();
				if(opObj.value(QStringLiteral("enabled")).toBool(true) == false)
					continue;
				if(!opObj.value(QStringLiteral("type")).toString().trimmed().isEmpty())
					enabledOps.push_back(opObj);
			}
			if(enabledOps.isEmpty())
				continue;

			const bool targetIsAnimation = target.resource.getType() == EResType::ANIMATION;
			const bool sourceIsAnimation = source.resource.getType() == EResType::ANIMATION;
			const QString explicitScope = item.value(QStringLiteral("scope")).toString().trimmed().toLower();
			const bool resourceScope = explicitScope == QStringLiteral("resource")
				|| (explicitScope.isEmpty() && !target.groupIndex.has_value() && !target.frameIndex.has_value());

			QSize targetSize;
			if(!frameSizeHelper(
				target.resource,
				target.groupIndex.value_or(0),
				target.frameIndex.value_or(0),
				targetSize
			))
			{
				continue;
			}

			// Detect menu-keying item.
			const auto menuKeyIt = std::find_if(
				enabledOps.begin(),
				enabledOps.end(),
				[](const QJsonObject & op)
				{
					return op.value(QStringLiteral("type")).toString().trimmed().toLower()
						== QStringLiteral("menu-keying");
				}
			);

			HighResMappingDefinition definition;
			definition.id = QStringLiteral("imgproc.%1.%2.%3")
				.arg(presetName.toLower().replace(QLatin1Char(' '), QLatin1Char('_')))
				.arg(QString::fromStdString(resourceMatchName(target.resource)))
				.arg(itemIndex);
			definition.groupId = QStringLiteral("imgproc.%1.%2")
				.arg(presetName.toLower().replace(QLatin1Char(' '), QLatin1Char('_')))
				.arg(QString::fromStdString(resourceMatchName(target.resource)));
			definition.target = target.resource;

			if(menuKeyIt != enabledOps.end())
			{
				const QJsonObject & op = *menuKeyIt;
				const QString bgText = op.value(QStringLiteral("background"))
					.toString()
					.trimmed()
					.isEmpty()
					? QStringLiteral("DATA/GAMSELBK.PCX")
					: op.value(QStringLiteral("background")).toString().trimmed();
				ConfigReference bg;
				if(!parseReference(bgText, bg) || !resolveReference(bg))
					continue;
				resolvePhysicalReference(bg);

				definition.sources.push_back(HighResMappingSource{
					source.resource,
					sourceIsAnimation
						? HighResMvp::ManifestInputType::ANIMATION
						: HighResMvp::ManifestInputType::IMAGE,
					"base",
					sourceIsAnimation ? source.groupIndex : std::nullopt,
					sourceIsAnimation ? source.frameIndex : std::nullopt,
					source.physicalPath,
					source.entry,
				});
				definition.sources.push_back(HighResMappingSource{
					bg.resource,
					bg.resource.getType() == EResType::ANIMATION
						? HighResMvp::ManifestInputType::ANIMATION
						: HighResMvp::ManifestInputType::IMAGE,
					"background",
					bg.resource.getType() == EResType::ANIMATION ? bg.groupIndex : std::nullopt,
					bg.resource.getType() == EResType::ANIMATION ? bg.frameIndex : std::nullopt,
					bg.physicalPath,
					bg.entry,
				});
				definition.mapping = baseMapping(
					definition.id,
					QString::fromStdString(target.resource.getName()),
					target.resource.getType(),
					QStringLiteral("special.menu-keying")
				);
				if(resourceScope)
				{
					definition.mapping.scope = "resource";
					definition.mapping.target.groupIndex.reset();
					definition.mapping.target.frameIndex.reset();
				}
				else if(targetIsAnimation)
				{
					definition.mapping.target.groupIndex = target.groupIndex;
					definition.mapping.target.frameIndex = target.frameIndex;
				}
				HighResMvp::ManifestMappingOperation mkOp;
				mkOp.type = "menu-keying";
				mkOp.x = op.value(QStringLiteral("x")).toInt(0);
				mkOp.y = op.value(QStringLiteral("y")).toInt(0);
				mkOp.horizontal = op.value(QStringLiteral("horizontal")).toBool(true);
				mkOp.vertical = op.value(QStringLiteral("vertical")).toBool(true);
				const int threshold = op.value(QStringLiteral("threshold")).toInt(48);
				if(threshold > 0 && threshold <= 255)
					mkOp.threshold = threshold;
				definition.mapping.operations.push_back(std::move(mkOp));
			}
			else
			{
				// Check requireExactMatch on any crop operation first.
				bool exactMatchOk = true;
				for(const QJsonObject & op : enabledOps)
				{
					if(op.value(QStringLiteral("type")).toString().trimmed().toLower()
							== QStringLiteral("crop")
						&& op.value(QStringLiteral("requireExactMatch")).toBool(false))
					{
						const int cx = op.value(QStringLiteral("x")).toInt(0);
						const int cy = op.value(QStringLiteral("y")).toInt(0);
						const int cw = op.value(QStringLiteral("width")).toInt(0);
						const int ch = op.value(QStringLiteral("height")).toInt(0);
						QImage srcImg;
						QImage tgtImg;
						HighResModGenerator::ResourceInfo srcInfo;
						HighResModGenerator::ResourceInfo tgtInfo;
						if(!HighResModGenerator::loadResourceFrame(
								source.resource, source.groupIndex, source.frameIndex, srcImg, srcInfo)
							|| !HighResModGenerator::loadResourceFrame(
								target.resource, target.groupIndex, target.frameIndex, tgtImg, tgtInfo)
							|| cw <= 0 || ch <= 0
							|| cx < 0 || cy < 0
							|| cx + cw > srcImg.width()
							|| cy + ch > srcImg.height()
							|| srcImg.copy(cx, cy, cw, ch).convertToFormat(QImage::Format_RGBA8888)
								!= tgtImg.convertToFormat(QImage::Format_RGBA8888))
						{
							exactMatchOk = false;
							break;
						}
					}
				}
				if(!exactMatchOk)
					continue;

				definition.sources.push_back(HighResMappingSource{
					source.resource,
					sourceIsAnimation
						? HighResMvp::ManifestInputType::ANIMATION
						: HighResMvp::ManifestInputType::IMAGE,
					"source",
					sourceIsAnimation ? source.groupIndex : std::nullopt,
					sourceIsAnimation ? source.frameIndex : std::nullopt,
					source.physicalPath,
					source.entry,
				});
				definition.mapping = baseMapping(
					definition.id,
					QString::fromStdString(target.resource.getName()),
					target.resource.getType(),
					QStringLiteral("precomposed")
				);
				if(resourceScope)
				{
					definition.mapping.scope = "resource";
					definition.mapping.target.groupIndex.reset();
					definition.mapping.target.frameIndex.reset();
				}
				else if(targetIsAnimation)
				{
					definition.mapping.target.groupIndex = target.groupIndex;
					definition.mapping.target.frameIndex = target.frameIndex;
				}

				// First step: upscale (reuses already-generated HD source via loadGeneratedSource).
				HighResMvp::ManifestMappingOperation upscaleOp;
				upscaleOp.type = "upscale";
				upscaleOp.input = "source";
				definition.mapping.operations.push_back(std::move(upscaleOp));

				bool hasExplicitResizeOrFit = false;
				bool addedBorderTargetSource = false;
				for(const QJsonObject & op : enabledOps)
				{
					const QString opType = op.value(QStringLiteral("type"))
						.toString()
						.trimmed()
						.toLower();
					if(opType == QStringLiteral("crop"))
					{
						const int cw = op.value(QStringLiteral("width")).toInt(0);
						const int ch = op.value(QStringLiteral("height")).toInt(0);
						if(cw <= 0 || ch <= 0)
							continue;
						HighResMvp::ManifestMappingOperation mOp;
						mOp.type = "crop";
						mOp.input = "source";
						mOp.x = op.value(QStringLiteral("x")).toInt(0);
						mOp.y = op.value(QStringLiteral("y")).toInt(0);
						mOp.width = cw;
						mOp.height = ch;
						definition.mapping.operations.push_back(std::move(mOp));
					}
					else if(opType == QStringLiteral("flip"))
					{
						const bool fh = op.value(QStringLiteral("horizontal")).toBool(false);
						const bool fv = op.value(QStringLiteral("vertical")).toBool(false);
						if(!fh && !fv)
							continue;
						HighResMvp::ManifestMappingOperation mOp;
						mOp.type = "flip";
						mOp.input = "source";
						mOp.horizontal = fh;
						mOp.vertical = fv;
						definition.mapping.operations.push_back(std::move(mOp));
					}
					else if(opType == QStringLiteral("rotate"))
					{
						const double angle = op.value(QStringLiteral("angle")).toDouble(0.0);
						if(!std::isfinite(angle) || std::abs(angle) < 1e-4)
							continue;
						HighResMvp::ManifestMappingOperation mOp;
						mOp.type = "rotate";
						mOp.input = "source";
						mOp.angle = angle;
						definition.mapping.operations.push_back(std::move(mOp));
					}
					else if(opType == QStringLiteral("resize"))
					{
						const int rw = op.value(QStringLiteral("width")).toInt(targetSize.width());
						const int rh = op.value(QStringLiteral("height")).toInt(targetSize.height());
						if(rw <= 0 || rh <= 0)
							continue;
						HighResMvp::ManifestMappingOperation mOp;
						mOp.type = "resize";
						mOp.input = "source";
						mOp.width = rw;
						mOp.height = rh;
						mOp.scaleWithOutput = true;
						definition.mapping.operations.push_back(std::move(mOp));
						hasExplicitResizeOrFit = true;
					}
					else if(opType == QStringLiteral("fit"))
					{
						const int fw = op.value(QStringLiteral("width")).toInt(targetSize.width());
						const int fh = op.value(QStringLiteral("height")).toInt(targetSize.height());
						if(fw <= 0 || fh <= 0)
							continue;
						HighResMvp::ManifestMappingOperation mOp;
						mOp.type = "fit";
						mOp.input = "source";
						mOp.fit = normalizedFit(op.value(QStringLiteral("fit")).toString(QStringLiteral("ASPECT_FIT")));
						mOp.width = fw;
						mOp.height = fh;
						mOp.scaleWithOutput = true;
						definition.mapping.operations.push_back(std::move(mOp));
						hasExplicitResizeOrFit = true;
					}
					else if(opType == QStringLiteral("fill-color"))
					{
						HighResMvp::ManifestMappingOperation mOp;
						mOp.type = "fill-color";
						mOp.input = "source";
						mOp.mode = op.value(QStringLiteral("mode"))
							.toString(QStringLiteral("background"))
							.trimmed()
							.toLower()
							.toStdString();
						mOp.color = op.value(QStringLiteral("color"))
							.toString(QStringLiteral("#000000"))
							.trimmed()
							.toLower()
							.toStdString();
						mOp.width = std::max(1, op.value(QStringLiteral("width")).toInt(1));
						mOp.opacity = std::clamp(op.value(QStringLiteral("opacity")).toDouble(1.0), 0.0, 1.0);
						mOp.scaleWithOutput = true;
						definition.mapping.operations.push_back(std::move(mOp));
					}
					else if(opType == QStringLiteral("strip-h3-shadow"))
					{
						HighResMvp::ManifestMappingOperation mOp;
						mOp.type = "strip-h3-shadow";
						mOp.input = "source";
						definition.mapping.operations.push_back(std::move(mOp));
					}
					else if(opType == QStringLiteral("composite-h3-shadow"))
					{
						const bool hasShadowGuide = std::any_of(
							definition.sources.begin(),
							definition.sources.end(),
							[](const HighResMappingSource & existing)
							{
								return existing.role == "shadow-guide";
							}
						);
						if(!hasShadowGuide)
						{
							definition.sources.push_back(HighResMappingSource{
								target.resource,
								targetIsAnimation
									? HighResMvp::ManifestInputType::ANIMATION
									: HighResMvp::ManifestInputType::IMAGE,
								"shadow-guide",
								targetIsAnimation ? target.groupIndex : std::nullopt,
								targetIsAnimation ? target.frameIndex : std::nullopt,
								target.physicalPath,
								target.entry,
							});
						}
						HighResMvp::ManifestMappingOperation mOp;
						mOp.type = "composite-h3-shadow";
						mOp.input = "source";
						mOp.guide = "shadow-guide";
						const QString sMode = op.value(QStringLiteral("mode"))
							.toString(QStringLiteral("auto"))
							.trimmed()
							.toLower();
						if(sMode == QStringLiteral("auto")
							|| sMode == QStringLiteral("guide")
							|| sMode == QStringLiteral("source")
							|| sMode == QStringLiteral("none"))
							mOp.mode = sMode.toStdString();
						definition.mapping.operations.push_back(std::move(mOp));
					}
					else if(opType == QStringLiteral("keep-black-border"))
					{
						if(!addedBorderTargetSource)
						{
							definition.sources.push_back(HighResMappingSource{
								target.resource,
								targetIsAnimation
									? HighResMvp::ManifestInputType::ANIMATION
									: HighResMvp::ManifestInputType::IMAGE,
								"black-border-target",
								targetIsAnimation ? target.groupIndex : std::nullopt,
								targetIsAnimation ? target.frameIndex : std::nullopt,
								target.physicalPath,
								target.entry,
							});
							addedBorderTargetSource = true;
						}
						HighResMvp::ManifestMappingOperation mOp;
						mOp.type = "keep-black-border";
						mOp.input = "source";
						mOp.guide = "black-border-target";
						const QString bMode = op.value(QStringLiteral("mode"))
							.toString()
							.trimmed()
							.toLower();
						if(bMode == QStringLiteral("original") || bMode == QStringLiteral("color"))
							mOp.mode = bMode.toStdString();
						const QString bColor = op.value(QStringLiteral("color"))
							.toString()
							.trimmed()
							.toLower();
						if(bColor.size() == 7 && bColor.startsWith(QLatin1Char('#')))
							mOp.color = bColor.toStdString();
						definition.mapping.operations.push_back(std::move(mOp));
					}
				}
				if(!hasExplicitResizeOrFit)
				{
					HighResMvp::ManifestMappingOperation fitOp;
					fitOp.type = "fit";
					fitOp.input = "source";
					fitOp.fit = "stretch";
					fitOp.width = targetSize.width();
					fitOp.height = targetSize.height();
					fitOp.scaleWithOutput = true;
					definition.mapping.operations.push_back(std::move(fitOp));
				}
				if(definition.sources.size() > 1)
					definition.mapping.mode = "compose";
			}

			QJsonObject metadataObject{
				{"mappingConfig", presetName},
				{"mappingFile", processFile},
				{"imageProcess", true},
			};
			definition.mapping.metadataJson = QString::fromUtf8(
				QJsonDocument(metadataObject).toJson(QJsonDocument::Compact)
			).toStdString();

			const std::string targetKey = resourceMatchName(target.resource);
			HighResMappingGroup & group = processGroups[targetKey];
			if(group.id.isEmpty())
			{
				group.id = definition.groupId;
				group.category = QObject::tr("Direct Image Processing");
				group.title = presetName;
				group.target = QString::fromStdString(target.resource.getName());
				group.source = QString::fromStdString(source.resource.getName());
				group.status = QObject::tr("Configured (%1)").arg(presetName);
				group.selectable = true;
				group.required = true;
				group.selected = true;
			}
			group.mappings.push_back(std::move(definition));
			++configuredCount;
		}
		for(auto & [targetName, configured] : processGroups)
		{
			configured.ruleCount = configured.mappings.size();
			mappingGroups.push_back(std::move(configured));
		}
	}

	if(configuredCount > 0)
	{
		logGlobal->info(
			"HD mappings: loaded %zu configured entries from %zu files, "
			"including %zu manual masks",
			configuredCount,
			static_cast<size_t>(mappingFiles.size()),
			configuredMaskCount
		);
	}
	return true;
}

void HighResMappingModel::loadSelection()
{
	QSettings settings(QStringLiteral("VCMI"), QStringLiteral("HighResGenerator"));
	const QStringList selectedValues =
		settings.value(QStringLiteral("selectedMappings")).toStringList();
	const QStringList deselectedValues =
		settings.value(QStringLiteral("deselectedMappings")).toStringList();
	const QSet<QString> selected(selectedValues.begin(), selectedValues.end());
	const QSet<QString> deselected(
		deselectedValues.begin(),
		deselectedValues.end()
	);
	for(HighResMappingGroup & group : mappingGroups)
	{
		if(!group.selectable)
		{
			group.selected = false;
		}
		else if(deselected.contains(group.id))
		{
			group.selected = false;
		}
		else if(selected.contains(group.id))
		{
			group.selected = true;
		}
		else
		{
			group.selected = group.required;
		}
	}
}
}
