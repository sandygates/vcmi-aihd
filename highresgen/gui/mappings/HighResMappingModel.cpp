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
		{"guide", QString::fromStdString(operation.guide)},
		{"fit", QString::fromStdString(operation.fit)},
		{"anchor", QString::fromStdString(operation.anchor)},
		{"x", operation.x},
		{"y", operation.y},
		{"width", operation.width},
		{"height", operation.height},
		{"left", operation.left},
		{"top", operation.top},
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
	operation.guide = object.value("guide").toString().toStdString();
	operation.fit = object.value("fit").toString(QStringLiteral("contain")).toStdString();
	operation.anchor = object.value("anchor").toString().toStdString();
	operation.x = object.value("x").toInt();
	operation.y = object.value("y").toInt();
	operation.width = object.value("width").toInt();
	operation.height = object.value("height").toInt();
	operation.left = object.value("left").toInt();
	operation.top = object.value("top").toInt();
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
	QStringList mappingRoots{
		sourceConfigDirectory(
			sourceDirectoryName,
			configDirectoryName
		)
	};
	for(const auto & path : VCMIDirs::get().dataPaths())
	{
		mappingRoots.push_back(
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
	std::sort(mappingFiles.begin(), mappingFiles.end());
	if(mappingFiles.empty())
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
				process[key] = entryProcess.value(key);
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
					else if(!normalized.isEmpty())
					{
						warnProcessField(
							QStringLiteral("shadowMode"),
							QStringLiteral(
								"expected 'auto', 'guide', 'source', or 'none'"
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
			QString backgroundMode = process
				.value(QStringLiteral("background"))
				.toString()
				.trimmed()
				.toLower();
			if(backgroundMode.isEmpty())
			{
				backgroundMode = processMetadata
					.value(QStringLiteral("backgroundMode"))
					.toString()
					.trimmed()
					.toLower();
			}
			const bool usesCleanTargetBackground =
				!specializedAlgorithm
				&& (backgroundMode == QStringLiteral("clean-target")
					|| backgroundMode == QStringLiteral("target"));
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

				if(usesCleanTargetBackground)
				{
					const std::string bgRole = targetRole.toStdString();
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

					std::vector<ExtraForegroundLayer> fgLayers;
					fgLayers.push_back({
						sourceRole.toStdString(),
						configuredCutout == QStringLiteral("MANUAL")
							? std::string("mask")
							: std::string{},
					});
					for(const ExtraForegroundLayer & extra : extraForegrounds)
						fgLayers.push_back(extra);

					for(size_t fgIndex = 0; fgIndex < fgLayers.size(); ++fgIndex)
					{
						int boxX = 0;
						int boxY = 0;
						int boxW = targetSize.width();
						int boxH = targetSize.height();
						if(static_cast<int>(fgIndex) < configuredPlacements.size())
						{
							const QJsonObject box =
								configuredPlacements.at(static_cast<int>(fgIndex)).toObject();
							const int pw = box.value(QStringLiteral("width")).toInt();
							const int ph = box.value(QStringLiteral("height")).toInt();
							if(pw > 0 && ph > 0)
							{
								boxX = box.value(QStringLiteral("x")).toInt();
								boxY = box.value(QStringLiteral("y")).toInt();
								boxW = pw;
								boxH = ph;
							}
						}
						appendForegroundOps(
							fgLayers[fgIndex].role,
							fgLayers[fgIndex].maskRole,
							fgIndex == 0,
							boxX,
							boxY,
							boxW,
							boxH,
							bgRole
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
			if(!specializedAlgorithm && keepBlackBorder)
			{
				HighResMvp::ManifestMappingOperation borderOperation;
				borderOperation.type = "keep-black-border";
				borderOperation.input = configuredOperations.isEmpty()
					? (usesCleanTargetBackground
						? targetRole.toStdString()
						: sourceRole.toStdString())
					: std::string{};
				borderOperation.guide = blackBorderTargetRole.toStdString();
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
			}
			if(!shadowMode.isEmpty() && shadowMode != QStringLiteral("auto"))
				metadata["shadowMode"] = shadowMode;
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
			struct AdventureReferenceCandidate
			{
				size_t count = 0;
				std::pair<size_t, size_t> firstTarget{0, 0};
			};
			std::map<std::pair<size_t, size_t>, AdventureReferenceCandidate>
				adventureSourceStats;
			for(const HighResMappingDefinition & definition : configured.mappings)
			{
				if(definition.mapping.processing.algorithm != "special.adventure-frame")
					continue;
				const auto sourceIt = std::find_if(
					definition.sources.begin(),
					definition.sources.end(),
					[](const HighResMappingSource & candidate)
					{
						return candidate.role == "source";
					}
				);
				if(sourceIt == definition.sources.end())
					continue;
				const std::pair<size_t, size_t> sourceKey{
					sourceIt->groupIndex.value_or(0),
					sourceIt->frameIndex.value_or(0),
				};
				const std::pair<size_t, size_t> targetKey{
					definition.mapping.target.groupIndex.value_or(0),
					definition.mapping.target.frameIndex.value_or(0),
				};
				auto [it, inserted] = adventureSourceStats.emplace(
					sourceKey,
					AdventureReferenceCandidate{1, targetKey}
				);
				if(!inserted)
				{
					++it->second.count;
					if(targetKey < it->second.firstTarget)
						it->second.firstTarget = targetKey;
				}
			}
			if(!adventureSourceStats.empty())
			{
				auto bestIt = adventureSourceStats.begin();
				for(auto it = adventureSourceStats.begin();
					it != adventureSourceStats.end();
					++it)
				{
					if(it->second.count > bestIt->second.count
						|| (it->second.count == bestIt->second.count
							&& it->second.firstTarget < bestIt->second.firstTarget))
					{
						bestIt = it;
					}
				}
				QJsonArray mappedSourceFrames;
				for(const auto & [sourceKey, stats] : adventureSourceStats)
				{
					Q_UNUSED(stats);
					mappedSourceFrames.append(QJsonArray{
						static_cast<qint64>(sourceKey.first),
						static_cast<qint64>(sourceKey.second),
					});
				}
				for(HighResMappingDefinition & definition : configured.mappings)
				{
					if(definition.mapping.processing.algorithm != "special.adventure-frame")
						continue;
					const QJsonDocument parsed = QJsonDocument::fromJson(
						QByteArray::fromStdString(definition.mapping.metadataJson)
					);
					QJsonObject metadata = parsed.isObject()
						? parsed.object()
						: QJsonObject{};
					metadata[QStringLiteral("referenceSourceGroup")] =
						static_cast<qint64>(bestIt->first.first);
					metadata[QStringLiteral("referenceSourceFrame")] =
						static_cast<qint64>(bestIt->first.second);
					metadata[QStringLiteral("referenceTargetGroup")] =
						static_cast<qint64>(bestIt->second.firstTarget.first);
					metadata[QStringLiteral("referenceTargetFrame")] =
						static_cast<qint64>(bestIt->second.firstTarget.second);
					metadata[QStringLiteral("mappedSourceFrames")] =
						mappedSourceFrames;
					definition.mapping.metadataJson = metadataJson(metadata);
				}
			}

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
