/*
 * HighResGenerationWebApi.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "../common/HighResDialogHelpers.h"
#include "../dialog/HighResModDialog.h"
#include "../schemes/HighResSchemeManager.h"

#include "../../core/generation/HighResAlgorithmCatalog.h"

#include "../../../lib/VCMIDirs.h"
#include "../../../lib/filesystem/CArchiveLoader.h"
#include "../../../lib/filesystem/Filesystem.h"
#include "../../../lib/modding/ModScope.h"
#include "../../../vcmiqt/convpathqstring.h"

#include <QBuffer>
#include <QImageReader>
#include <QPainter>

using namespace HighResUi;

namespace
{
QString imageDataUrl(const QImage & image)
{
	if(image.isNull())
		return {};
	QByteArray data;
	QBuffer buffer(&data);
	buffer.open(QIODevice::WriteOnly);
	image.save(&buffer, "PNG");
	return QStringLiteral("data:image/png;base64,")
		+ QString::fromLatin1(data.toBase64());
}

QVariantList treePath(const QJsonObject & payload)
{
	QVariantList result;
	for(const QJsonValue & value : payload.value("path").toArray())
		result.push_back(value.toInt());
	return result;
}

bool samePathPrefix(
	const QVariantList & left,
	const QVariantList & right
)
{
	if(left.size() != right.size())
		return false;
	for(int index = 0; index + 1 < left.size(); ++index)
	{
		if(left[index].toInt() != right[index].toInt())
			return false;
	}
	return true;
}

QString relativeSourcePath(const boost::filesystem::path & value)
{
	const QString absolute = QDir::fromNativeSeparators(pathToQString(value));
	if(!QDir::isAbsolutePath(absolute))
		return QDir::cleanPath(absolute);

	const auto relativeTo = [&absolute](const boost::filesystem::path & basePath)
	{
		const QString base = QDir::fromNativeSeparators(pathToQString(basePath));
		const QString relative = QDir::fromNativeSeparators(
			QDir(base).relativeFilePath(absolute)
		);
		if(
			!QDir::isAbsolutePath(relative)
			&& !relative.startsWith(QStringLiteral("../"))
			&& relative != QStringLiteral("..")
		)
		{
			return QDir::cleanPath(relative);
		}
		return QString();
	};

	QString relative = relativeTo(VCMIDirs::get().userDataPath());
	if(!relative.isEmpty())
		return relative;
	for(const boost::filesystem::path & dataPath : VCMIDirs::get().dataPaths())
	{
		relative = relativeTo(dataPath);
		if(!relative.isEmpty())
			return relative;
	}
	return QDir::cleanPath(absolute);
}

std::pair<QString, QString> builtinSourceLocation(
	const ResourcePath & resource
)
{
	const ISimpleResourceLoader * loader =
		CResourceHandler::get(ModScope::scopeBuiltin());
	if(loader == nullptr)
		return {};

	const std::vector<const ISimpleResourceLoader *> providers =
		loader->getResourcesWithName(resource);
	const ISimpleResourceLoader * provider =
		providers.empty() ? loader : providers.back();
	if(const auto * archive = dynamic_cast<const CArchiveLoader *>(provider))
	{
		const auto & entries = archive->getEntries();
		const auto entry = entries.find(resource);
		return {
			relativeSourcePath(archive->getArchivePath()),
			entry == entries.end()
				? QString::fromStdString(resource.getOriginalName())
				: QString::fromStdString(entry->second.name),
		};
	}
	if(const auto file = provider->getResourceName(resource))
		return {relativeSourcePath(*file), QStringLiteral("-")};

	try
	{
		return {
			QString::fromStdString(provider->getFullFileURI(resource)),
			QString::fromStdString(resource.getName()),
		};
	}
	catch(const std::exception &)
	{
		return {};
	}
}

QString sourcePathForResource(
	const std::map<
		ResourcePath,
		std::vector<HighResGeneration::ResourceSourceLocation>
	> & sources,
	const ResourcePath & resource,
	bool allowBuiltinFallback,
	QString * entry = nullptr
)
{
	const auto found = sources.find(resource);
	if(found == sources.end() || found->second.empty())
	{
		if(allowBuiltinFallback)
		{
			const auto [path, builtinEntry] = builtinSourceLocation(resource);
			if(entry)
				*entry = builtinEntry;
			return path;
		}
		if(entry)
			entry->clear();
		return {};
	}
	if(entry)
		*entry = found->second.back().entry;
	return found->second.back().path;
}
}

std::optional<ResourcePath> HighResModDialog::guiResourceById(
	const QString & id
) const
{
	for(const auto & [category, resources] : resourceModel->resourceCatalog)
	{
		Q_UNUSED(category);
		for(const ResourcePath & resource : resources)
		{
			if(resourceWebId(resource) == id)
				return resource;
		}
	}
	return std::nullopt;
}

std::vector<ResourcePath> HighResModDialog::guiResourcesByIds(
	const QJsonArray & ids
) const
{
	std::vector<ResourcePath> resources;
	QHash<QString, ResourcePath> lookup;
	for(const auto & [category, categoryResources] : resourceModel->resourceCatalog)
	{
		Q_UNUSED(category);
		for(const ResourcePath & resource : categoryResources)
			lookup.insert(resourceWebId(resource), resource);
	}
	QSet<QString> seen;
	for(const QJsonValue & value : ids)
	{
		const QString id = value.toString();
		if(id.isEmpty() || seen.contains(id))
			continue;
		const auto resource = lookup.constFind(id);
		if(resource != lookup.constEnd())
		{
			seen.insert(id);
			resources.push_back(resource.value());
		}
	}
	return resources;
}

QJsonArray HighResModDialog::guiSelectedResourceIds() const
{
	QJsonArray result;
	for(const auto & [category, resources] : resourceModel->resourceCatalog)
	{
		Q_UNUSED(category);
		for(const ResourcePath & resource : resources)
		{
			if(
				resourceModel->selectedResourceKeys.contains(
					resourceCacheKey(resource)
				)
			)
			{
				result.append(resourceWebId(resource));
			}
		}
	}
	return result;
}

QJsonObject HighResModDialog::guiResourceMetadata(
	const QJsonObject & payload,
	int & status
)
{
	const QJsonArray ids = payload.value("ids").toArray();
	if(ids.size() > 256)
	{
		status = 400;
		return {
			{"ok", false},
			{"error", tr("Too many resource metadata requests.")},
		};
	}

	QJsonArray result;
	for(const ResourcePath & resource : guiResourcesByIds(ids))
	{
		const QString key = resourceCacheKey(resource);
		auto info = resourceModel->resourceInfoCache.value(key);
		if(!resourceModel->resourceInfoCache.contains(key))
		{
			HighResModGenerator::ResourceInfo inspected;
			if(HighResModGenerator::inspectResource(resource, inspected))
			{
				info = inspected;
				resourceModel->resourceInfoCache.insert(key, info);
			}
		}

		const bool available = info.dimensions.isValid();
		result.append(QJsonObject{
			{"id", resourceWebId(resource)},
			{"available", available},
			{"width", available ? info.dimensions.width() : 0},
			{"height", available ? info.dimensions.height() : 0},
			{"frameCount", available ? std::max(1, info.frameCount) : 0},
		});
	}

	status = 200;
	return {
		{"ok", true},
		{"resources", result},
	};
}

QJsonObject HighResModDialog::guiResourceDetail(
	const QJsonObject & payload,
	int & status
)
{
	const auto resource = guiResourceById(payload.value("id").toString());
	if(!resource)
	{
		status = 404;
		return {
			{"ok", false},
			{"error", tr("Resource was not found.")},
		};
	}

	const QString id = resourceWebId(*resource);
	const QString key = resourceCacheKey(*resource);
	HighResModGenerator::ResourceInfo info =
		resourceModel->resourceInfoCache.value(key);
	if(guiPreviewResourceId != id)
	{
		guiPreviewResourceId = id;
		guiPreviewFrames.clear();
		guiPreviewFrameReferences.clear();
		guiPreviewSourceData.clear();
		guiPreviewGeneratedPaths.clear();
		guiPreviewGeneratedFactor = 1;
		QImage firstFrame;
		HighResModGenerator::ResourceInfo snapshotInfo;
		if(HighResModGenerator::loadResourcePreviewSnapshot(
			   *resource,
			   guiPreviewSourceData,
			   snapshotInfo,
			   guiPreviewFrameReferences,
			   firstFrame
		   ))
		{
			info = snapshotInfo;
			const int frameCount = std::max<int>(
				1,
				info.animation
					? static_cast<int>(guiPreviewFrameReferences.size())
					: 1
			);
			info.frameCount = frameCount;
			guiPreviewFrames.resize(frameCount);
			guiPreviewFrames[0] = std::move(firstFrame);
		}
		else
		{
			HighResModGenerator::ResourceInfo inspected;
			if(HighResModGenerator::inspectResource(*resource, inspected))
				info = inspected;
			info.frameCount = std::max(1, info.frameCount);
			guiPreviewFrames.resize(info.frameCount);
		}
	}
	else if(
		guiPreviewFrames.isEmpty()
		|| guiPreviewSourceData.isEmpty()
	)
	{
		HighResModGenerator::ResourceInfo inspected;
		if(HighResModGenerator::inspectResource(*resource, inspected))
			info = inspected;
		info.frameCount = std::max(1, info.frameCount);
		guiPreviewFrames.resize(info.frameCount);
	}
	resourceModel->resourceInfoCache.insert(key, info);

	const quint8 generatedMask = generatedScaleMaskForResource(*resource);
	std::vector<int> generatedScales;
	QJsonArray generatedScaleArray;
	for(const int scale : HighResModGenerator::supportedScales)
	{
		if(generatedMask & (1u << scale))
		{
			generatedScales.push_back(scale);
			generatedScaleArray.append(scale);
		}
	}
	const auto generated = HighResModGenerator::generatedResourceInfo(
		*resource,
		resourceModel->algorithmForResource(*resource),
		generatedScales,
		true,
		generatedModPathForSelection(
			resourceModel->algorithmForResource(*resource)
		)
	);
	guiPreviewGeneratedPaths = generatedPreviewPaths(
		*resource,
		generated,
		&guiPreviewFrameReferences
	);
	for(const QString & path : guiPreviewGeneratedPaths)
	{
		if(path.isEmpty())
			continue;
		QImageReader reader(path);
		reader.setDecideFormatFromContent(true);
		const QSize generatedSize = reader.size();
		if(
			generatedSize.width() > 0
			&& info.dimensions.width() > 0
		)
		{
			guiPreviewGeneratedFactor = std::max(
				2,
				qRound(
					static_cast<double>(generatedSize.width())
					/ info.dimensions.width()
				)
			);
		}
		break;
	}

	QString sourceEntry;
	const QString sourcePath = sourcePathForResource(
		resourceModel->resourceSources,
		*resource,
		isDataSourceSelected(),
		&sourceEntry
	);
	const int frameCount = std::max<int>(
		1,
		info.frameCount > 0
			? info.frameCount
			: static_cast<int>(guiPreviewFrames.size())
	);
	QImage firstFrame;
	for(const QImage & frame : guiPreviewFrames)
	{
		if(!frame.isNull())
		{
			firstFrame = frame;
			break;
		}
	}

	status = 200;
	return {
		{"ok", true},
		{"id", id},
		{"name", QFileInfo(QString::fromStdString(
			resource->getOriginalName()
		)).fileName()},
		{"path", QString::fromStdString(resource->getOriginalName())},
		{"width", info.dimensions.width()},
		{"height", info.dimensions.height()},
		{"frameCount", frameCount},
		{"size", static_cast<double>(info.byteSize)},
		{"isDef", resource->getType() == EResType::ANIMATION},
		{"animation", resourceModel->animationForResource(*resource)},
		{"sourcePath", sourcePath},
		{"sourceEntry", sourceEntry},
		{"reference", resourceModel->resourceReferences.value(key)},
		{"generated", generated.generated},
		{"generatedScales", generatedScaleArray},
		{"generatedFactor", guiPreviewGeneratedFactor},
		{"selected", resourceModel->selectedResourceKeys.contains(key)},
		{"excluded", resourceModel->generationExcludedResourceKeys.contains(key)},
		{"unavailable", resourceModel->unavailableResourceKeys.contains(key)},
		{"preview", imageDataUrl(firstFrame)},
	};
}

QJsonObject HighResModDialog::guiPreviewRequest(
	const QJsonObject & payload,
	int & status
)
{
	const auto resource = guiResourceById(payload.value("id").toString());
	if(!resource)
	{
		status = 404;
		return {
			{"ok", false},
			{"error", tr("Resource was not found.")},
		};
	}
	if(guiPreviewResourceId != resourceWebId(*resource))
	{
		int detailStatus = 200;
		const QJsonObject detail = guiResourceDetail(
			{{"id", resourceWebId(*resource)}},
			detailStatus
		);
		if(detailStatus != 200)
			return detail;
	}
	if(guiPreviewFrames.empty())
	{
		status = 422;
		return {
			{"ok", false},
			{"error", tr("Preview is unavailable.")},
		};
	}

	QString mode = payload.value("mode").toString(
		QStringLiteral("original")
	);
	if(
		mode != QStringLiteral("original")
		&& mode != QStringLiteral("scaled")
		&& mode != QStringLiteral("ai")
		&& mode != QStringLiteral("split")
		&& mode != QStringLiteral("side-by-side")
	)
	{
		mode = QStringLiteral("original");
	}

	return guiPreviewFramePayload(
		*resource,
		mode,
		payload.value("frame").toInt(0),
		status
	);
}

QJsonObject HighResModDialog::guiPreviewSequenceRequest(
	const QJsonObject & payload,
	int & status
)
{
	const auto resource = guiResourceById(payload.value("id").toString());
	if(!resource)
	{
		status = 404;
		return {
			{"ok", false},
			{"error", tr("Resource was not found.")},
		};
	}

	QString mode = payload.value("mode").toString(
		QStringLiteral("original")
	);
	if(
		mode != QStringLiteral("original")
		&& mode != QStringLiteral("scaled")
		&& mode != QStringLiteral("ai")
		&& mode != QStringLiteral("split")
		&& mode != QStringLiteral("side-by-side")
	)
	{
		mode = QStringLiteral("original");
	}

	int firstStatus = 200;
	const QJsonObject first = guiPreviewRequest(
		{
			{"id", resourceWebId(*resource)},
			{"mode", mode},
			{"frame", 0},
		},
		firstStatus
	);
	if(firstStatus != 200)
		return first;

	const int frameCount = std::max(1, first.value("frameCount").toInt(1));
	QJsonArray frames;
	const auto appendFrame = [&frames](const QJsonObject & rendered)
	{
		QJsonObject frame{
			{"width", rendered.value("width")},
			{"height", rendered.value("height")},
			{"image", rendered.value("image")},
		};
		if(rendered.contains("left"))
			frame["left"] = rendered.value("left");
		if(rendered.contains("right"))
			frame["right"] = rendered.value("right");
		frames.append(frame);
	};
	appendFrame(first);
	for(int frameIndex = 1; frameIndex < frameCount; ++frameIndex)
	{
		int frameStatus = 200;
		const QJsonObject rendered = guiPreviewFramePayload(
			*resource,
			mode,
			frameIndex,
			frameStatus
		);
		if(frameStatus != 200)
		{
			status = frameStatus;
			return rendered;
		}
		appendFrame(rendered);
	}

	status = 200;
	return {
		{"ok", true},
		{"id", resourceWebId(*resource)},
		{"mode", mode},
		{"frameCount", frameCount},
		{"width", first.value("width")},
		{"height", first.value("height")},
		{"generatedFactor", first.value("generatedFactor")},
		{"generatedAvailable", first.value("generatedAvailable")},
		{"frames", frames},
	};
}

QJsonObject HighResModDialog::guiPreviewFramePayload(
	const ResourcePath & resource,
	const QString & mode,
	int requestedFrame,
	int & status
)
{
	const int frameCount = static_cast<int>(guiPreviewFrames.size());
	if(frameCount <= 0)
	{
		status = 422;
		return {
			{"ok", false},
			{"error", tr("Preview is unavailable.")},
		};
	}
	const int frameIndex = ((requestedFrame % frameCount) + frameCount) % frameCount;
	QImage original = guiPreviewFrames.at(frameIndex);
	if(
		original.isNull()
		&& resource.getType() == EResType::ANIMATION
		&& frameIndex < static_cast<int>(guiPreviewFrameReferences.size())
		&& !guiPreviewSourceData.isEmpty()
	)
	{
		const auto & reference = guiPreviewFrameReferences.at(frameIndex);
		QImage loadedFrame;
		if(HighResModGenerator::decodeResourceFrame(
			   guiPreviewSourceData,
			   reference,
			   loadedFrame
		   ))
		{
			QImage firstFrame;
			for(const QImage & candidate : guiPreviewFrames)
			{
				if(!candidate.isNull())
				{
					firstFrame = candidate;
					break;
				}
			}
			if(
				!firstFrame.isNull()
				&& firstFrame.size() != loadedFrame.size()
			)
			{
				loadedFrame = loadedFrame.scaled(
					firstFrame.size(),
					Qt::IgnoreAspectRatio,
					Qt::SmoothTransformation
				);
			}
			guiPreviewFrames[frameIndex] = loadedFrame;
			original = std::move(loadedFrame);
		}
	}
	if(original.isNull())
	{
		const auto found = std::find_if(
			guiPreviewFrames.cbegin(),
			guiPreviewFrames.cend(),
			[](const QImage & candidate)
			{
				return !candidate.isNull();
			}
		);
		if(found != guiPreviewFrames.cend())
			original = *found;
	}
	if(original.isNull())
	{
		status = 422;
		return {
			{"ok", false},
			{"error", tr("Preview is unavailable.")},
		};
	}

	QImage ai;
	const bool usesGeneratedImage =
		mode == QStringLiteral("ai")
		|| mode == QStringLiteral("split")
		|| mode == QStringLiteral("side-by-side");
	if(usesGeneratedImage && !guiPreviewGeneratedPaths.isEmpty())
	{
		const int generatedIndex = ((frameIndex % guiPreviewGeneratedPaths.size())
			+ guiPreviewGeneratedPaths.size()) % guiPreviewGeneratedPaths.size();
		const QString path = guiPreviewGeneratedPaths.at(generatedIndex);
		if(!path.isEmpty())
			ai = QImage(path);
	}

	const int scaleFactor = std::max(2, guiPreviewGeneratedFactor);
	QImage scaled;
	if(
		mode == QStringLiteral("scaled")
		|| (
			(mode == QStringLiteral("split")
				|| mode == QStringLiteral("side-by-side"))
			&& !ai.isNull()
		)
	)
	{
		scaled = scaleWithXbrz(original, scaleFactor);
	}
	QImage result = original;
	QImage splitLeft;
	QImage splitRight;
	if(mode == QStringLiteral("scaled") && !scaled.isNull())
	{
		result = scaled;
	}
	else if(
		(mode == QStringLiteral("ai") || mode == QStringLiteral("split"))
		&& !ai.isNull()
	)
	{
		result = ai;
		if(mode == QStringLiteral("split"))
		{
			splitLeft = scaled.scaled(
				ai.size(),
				Qt::IgnoreAspectRatio,
				Qt::FastTransformation
			);
			splitRight = ai;
		}
	}
	else if(mode == QStringLiteral("side-by-side") && !ai.isNull())
	{
		const QImage left = scaled.scaled(
			ai.size(),
			Qt::KeepAspectRatio,
			Qt::SmoothTransformation
		);
		QImage composite(
			ai.width() * 2 + 2,
			ai.height(),
			QImage::Format_ARGB32_Premultiplied
		);
		composite.fill(Qt::transparent);
		QPainter painter(&composite);
		painter.drawImage(
			0,
			(ai.height() - left.height()) / 2,
			left
		);
		painter.fillRect(ai.width(), 0, 2, ai.height(), QColor(110, 120, 130));
		painter.drawImage(ai.width() + 2, 0, ai);
		painter.end();
		result = composite;
	}

	status = 200;
	QJsonObject response{
		{"ok", true},
		{"id", resourceWebId(resource)},
		{"mode", mode},
		{"frame", frameIndex},
		{"frameCount", frameCount},
		{"width", result.width()},
		{"height", result.height()},
		{"generatedFactor", guiPreviewGeneratedFactor},
		{"generatedAvailable", !guiPreviewGeneratedPaths.isEmpty()},
		{"image", imageDataUrl(result)},
	};
	if(!splitLeft.isNull() && !splitRight.isNull())
	{
		response["left"] = imageDataUrl(splitLeft);
		response["right"] = imageDataUrl(splitRight);
	}
	return response;
}

QJsonObject HighResModDialog::guiTreeRequest(
	const QJsonObject & payload,
	int & status
)
{
	if(selectionLocked || sourceLoading || !resourceModel->treeReady)
	{
		status = 423;
		return {
			{"ok", false},
			{"error", tr("The resource tree is locked.")},
		};
	}

	const QString operation = payload.value("operation").toString();
	const int groupIndex = payload.value("groupIndex").toInt(-1);
	QVariantList path = treePath(payload);
	bool changed = false;
	std::vector<ResourcePath> animationChangedResources;

	if(operation == QStringLiteral("save"))
	{
		QString error;
		if(!writeResourceTree(error))
		{
			logGlobal->error(
				"Failed to save resource tree: %s",
				error.toStdString()
			);
			status = 500;
			return {
				{"ok", false},
				{"error", tr("Failed to save resource tree: %1").arg(error)},
			};
		}
		status = 200;
		return {
			{"ok", true},
		};
	}
	if(operation == QStringLiteral("animation"))
	{
		if(!payload.value("animation").isBool())
		{
			status = 400;
			return {
				{"ok", false},
				{"error", tr("Animation state must be a boolean.")},
			};
		}
		const std::vector<ResourcePath> resources = guiResourcesByIds(
			payload.value("ids").toArray()
		);
		if(resources.empty())
		{
			status = 404;
			return {
				{"ok", false},
				{"error", tr("Resources were not found.")},
			};
		}
		const bool animation = payload.value("animation").toBool();
		for(const ResourcePath & resource : resources)
		{
			if(animation == (resource.getType() == EResType::ANIMATION))
				resourceModel->resourceAnimationOverrides.erase(resource);
			else
				resourceModel->resourceAnimationOverrides.insert_or_assign(
					resource,
					animation
				);
			animationChangedResources.push_back(resource);
		}
		changed = true;
	}

	const auto targetsVirtualGroup = [this](int index)
	{
		return index >= 0
			&& index < static_cast<int>(resourceModel->resourceTreeGroups.size())
			&& resourceModel->resourceTreeGroups[index].virtualGroup;
	};
	if(targetsVirtualGroup(groupIndex))
	{
		status = 409;
		return {
			{"ok", false},
			{"error", tr("The physical directory structure is read-only.")},
		};
	}
	if(
		operation == QStringLiteral("move-node")
		&& targetsVirtualGroup(payload.value("targetGroupIndex").toInt(-1))
	)
	{
		status = 409;
		return {
			{"ok", false},
			{"error", tr("The physical directory structure is read-only.")},
		};
	}

	if(operation == QStringLiteral("rename-root"))
	{
		const QString name = payload.value("name").toString().trimmed();
		if(name.isEmpty())
		{
			status = 400;
			return {{"ok", false}, {"error", tr("Name is empty.")}};
		}
		if(isReservedResourceTreeName(name))
		{
			status = 409;
			return {{"ok", false}, {"error", tr("\"%1\" is a reserved directory name.").arg(name)}};
		}
		resourceModel->resourceTreeRootName = name;
		changed = true;
	}
	if(operation == QStringLiteral("add-group"))
	{
		const QString name = payload.value("name").toString().trimmed();
		if(name.isEmpty())
		{
			status = 400;
			return {{"ok", false}, {"error", tr("Group name is empty.")}};
		}
		if(isReservedResourceTreeName(name))
		{
			status = 409;
			return {{"ok", false}, {"error", tr("\"%1\" is a reserved directory name.").arg(name)}};
		}
		ResourceTreeGroup group;
		group.name = name;
		resourceModel->resourceTreeGroups.push_back(std::move(group));
		changed = true;
	}
	else if(operation == QStringLiteral("add-folder"))
	{
		const QString name = payload.value("name").toString().trimmed();
		if(
			name.isEmpty()
			|| groupIndex < 0
			|| groupIndex >= static_cast<int>(
				resourceModel->resourceTreeGroups.size()
			)
		)
		{
			status = 400;
			return {{"ok", false}, {"error", tr("Invalid folder location.")}};
		}
		if(isReservedResourceTreeName(name))
		{
			status = 409;
			return {{"ok", false}, {"error", tr("\"%1\" is a reserved directory name.").arg(name)}};
		}
		std::vector<ResourceTreeFolder> * siblings = nullptr;
		if(path.isEmpty())
		{
			siblings = &resourceModel->resourceTreeGroups[groupIndex].folders;
		}
		else if(ResourceTreeFolder * parent = nodeForPath(groupIndex, path))
		{
			siblings = &parent->children;
		}
		if(!siblings)
		{
			status = 404;
			return {{"ok", false}, {"error", tr("Parent folder was not found.")}};
		}
		ResourceTreeFolder folder;
		folder.name = name;
		folder.selectedByDefault = true;
		siblings->push_back(std::move(folder));
		changed = true;
	}
	else if(operation == QStringLiteral("rename"))
	{
		const QString name = payload.value("name").toString().trimmed();
		if(name.isEmpty())
		{
			status = 400;
			return {{"ok", false}, {"error", tr("Name is empty.")}};
		}
		if(isReservedResourceTreeName(name))
		{
			status = 409;
			return {{"ok", false}, {"error", tr("\"%1\" is a reserved directory name.").arg(name)}};
		}
		if(
			groupIndex < 0
			|| groupIndex >= static_cast<int>(resourceModel->resourceTreeGroups.size())
		)
		{
			status = 404;
			return {{"ok", false}, {"error", tr("Group was not found.")}};
		}
		if(path.isEmpty())
		{
			resourceModel->resourceTreeGroups[groupIndex].name = name;
			changed = true;
		}
		else if(ResourceTreeFolder * node = nodeForPath(groupIndex, path))
		{
			node->name = name;
			changed = true;
		}
	}
	else if(operation == QStringLiteral("delete"))
	{
		if(
			groupIndex < 0
			|| groupIndex >= static_cast<int>(resourceModel->resourceTreeGroups.size())
		)
		{
			status = 404;
			return {{"ok", false}, {"error", tr("Group was not found.")}};
		}
		std::function<void(const ResourceTreeFolder &)> removeSelections;
		removeSelections = [this, &removeSelections](const ResourceTreeFolder & node)
		{
			for(const ResourcePath & resource : node.files)
				resourceModel->selectedResourceKeys.remove(resourceCacheKey(resource));
			for(const ResourceTreeFolder & child : node.children)
				removeSelections(child);
		};
		if(path.isEmpty())
		{
			ResourceTreeGroup & group = resourceModel->resourceTreeGroups[groupIndex];
			for(const ResourcePath & resource : group.files)
				resourceModel->selectedResourceKeys.remove(resourceCacheKey(resource));
			for(const ResourceTreeFolder & folder : group.folders)
				removeSelections(folder);
			resourceModel->resourceTreeGroups.erase(
				resourceModel->resourceTreeGroups.begin() + groupIndex
			);
			changed = true;
		}
		else
		{
			QVariantList parentPath = path.mid(0, path.size() - 1);
			std::vector<ResourceTreeFolder> * siblings = parentPath.isEmpty()
				? &resourceModel->resourceTreeGroups[groupIndex].folders
				: nullptr;
			if(!parentPath.isEmpty())
			{
				if(ResourceTreeFolder * parent = nodeForPath(groupIndex, parentPath))
					siblings = &parent->children;
			}
			const int nodeIndex = path.back().toInt();
			if(
				!siblings
				|| nodeIndex < 0
				|| nodeIndex >= static_cast<int>(siblings->size())
			)
			{
				status = 404;
				return {{"ok", false}, {"error", tr("Folder was not found.")}};
			}
			removeSelections(siblings->at(nodeIndex));
			siblings->erase(siblings->begin() + nodeIndex);
			changed = true;
		}
	}
	else if(
		operation == QStringLiteral("algorithm")
		|| operation == QStringLiteral("mark")
	)
	{
		const QString algorithm = payload.value("algorithm").toString(
			QStringLiteral("realesrgan")
		);
		const bool skip = algorithm.compare(QStringLiteral("none"), Qt::CaseInsensitive) == 0
			|| algorithm.compare(QStringLiteral("skip"), Qt::CaseInsensitive) == 0
			|| algorithm == QStringLiteral("-1");
		std::optional<HighResModGenerator::EAlgorithm> selectedAlgorithm;
		if(!skip)
		{
			selectedAlgorithm = HighResGeneration::algorithmFromKey(algorithm);
			if(!selectedAlgorithm
				|| !HighResGeneration::isGeneratorCoreAlgorithm(*selectedAlgorithm))
			{
				status = 400;
				return {
					{"ok", false},
					{"error", tr("The selected HD scheme is unknown.")},
				};
			}
			if(schemeManager->schemeForAlgorithm(*selectedAlgorithm) == nullptr)
			{
				status = 400;
				return {
					{"ok", false},
					{"error", tr("The selected HD scheme is no longer available.")},
				};
			}
			if(!schemeManager->isReady(*selectedAlgorithm))
			{
				status = 409;
				return {
					{"ok", false},
					{"error", tr("The selected HD scheme is not installed. Install it from Model schemes in the Qt window.")},
				};
			}
		}
		const bool marked = payload.value("marked").toBool(false);
		std::function<void(ResourceTreeFolder &)> updateNode;
		updateNode = [&](ResourceTreeFolder & node)
		{
			if(operation == QStringLiteral("mark"))
				node.marked = marked;
			if(operation == QStringLiteral("algorithm"))
			{
				node.skipGeneration = skip;
				if(selectedAlgorithm)
					node.algorithm = *selectedAlgorithm;
			}
			for(ResourceTreeFolder & child : node.children)
				updateNode(child);
		};
		if(
			groupIndex < 0
			|| groupIndex >= static_cast<int>(resourceModel->resourceTreeGroups.size())
		)
		{
			status = 404;
			return {{"ok", false}, {"error", tr("Group was not found.")}};
		}
		if(path.isEmpty())
		{
			ResourceTreeGroup & group =
				resourceModel->resourceTreeGroups[groupIndex];
			if(operation == QStringLiteral("mark"))
				group.marked = marked;
			if(operation == QStringLiteral("algorithm"))
			{
				group.skipGeneration = skip;
				if(selectedAlgorithm)
					group.algorithm = *selectedAlgorithm;
			}
			for(ResourceTreeFolder & folder :
				group.folders)
			{
				updateNode(folder);
			}
			changed = true;
		}
		else if(ResourceTreeFolder * node = nodeForPath(groupIndex, path))
		{
			updateNode(*node);
			changed = true;
		}
	}
	else if(operation == QStringLiteral("move-resources"))
	{
		const bool rootTarget = groupIndex == -1 && path.isEmpty();
		if(
			!rootTarget
			&& (
				groupIndex < 0
				|| groupIndex >= static_cast<int>(
					resourceModel->resourceTreeGroups.size()
				)
			)
		)
		{
			status = 400;
			return {{"ok", false}, {"error", tr("Invalid target folder.")}};
		}
		ResourceTreeFolder * target = path.isEmpty()
			? nullptr
			: nodeForPath(groupIndex, path);
		std::vector<ResourcePath> * targetFiles = rootTarget
			? &resourceModel->resourceTreeRootFiles
			: target
			? &target->files
			: path.isEmpty()
				? &resourceModel->resourceTreeGroups[groupIndex].files
				: nullptr;
		const std::vector<ResourcePath> resources = guiResourcesByIds(
			payload.value("ids").toArray()
		);
		if(!targetFiles || resources.empty())
		{
			status = 404;
			return {{"ok", false}, {"error", tr("Resources or target were not found.")}};
		}
		QSet<QString> movedKeys;
		for(const ResourcePath & resource : resources)
			movedKeys.insert(resourceCacheKey(resource));
		std::function<void(ResourceTreeFolder &)> removeResources;
		removeResources = [&](ResourceTreeFolder & node)
		{
			node.files.erase(
				std::remove_if(
					node.files.begin(),
					node.files.end(),
					[&](const ResourcePath & resource)
					{
						return movedKeys.contains(resourceCacheKey(resource));
					}
				),
				node.files.end()
			);
			for(ResourceTreeFolder & child : node.children)
				removeResources(child);
		};
		resourceModel->resourceTreeRootFiles.erase(
			std::remove_if(
				resourceModel->resourceTreeRootFiles.begin(),
				resourceModel->resourceTreeRootFiles.end(),
				[&](const ResourcePath & resource)
				{
					return movedKeys.contains(resourceCacheKey(resource));
				}
			),
			resourceModel->resourceTreeRootFiles.end()
		);
		for(ResourceTreeGroup & group : resourceModel->resourceTreeGroups)
		{
			group.files.erase(
				std::remove_if(
					group.files.begin(),
					group.files.end(),
					[&](const ResourcePath & resource)
					{
						return movedKeys.contains(resourceCacheKey(resource));
					}
				),
				group.files.end()
			);
			for(ResourceTreeFolder & folder : group.folders)
				removeResources(folder);
		}
		targetFiles->insert(
			targetFiles->end(),
			resources.begin(),
			resources.end()
		);
		std::sort(
			targetFiles->begin(),
			targetFiles->end(),
			[](const ResourcePath & left, const ResourcePath & right)
			{
				return resourceNameLess(
					left.getOriginalName(),
					right.getOriginalName()
				);
			}
		);
		changed = true;
	}
	else if(operation == QStringLiteral("move-node"))
	{
		const int targetGroupIndex =
			payload.value("targetGroupIndex").toInt(-1);
		QVariantList targetPath;
		for(const QJsonValue & value : payload.value("targetPath").toArray())
			targetPath.push_back(value.toInt());
		const bool after = payload.value("after").toBool(false);
		if(
			groupIndex < 0
			|| groupIndex >= static_cast<int>(resourceModel->resourceTreeGroups.size())
			|| targetGroupIndex < 0
			|| targetGroupIndex >= static_cast<int>(resourceModel->resourceTreeGroups.size())
		)
		{
			status = 400;
			return {{"ok", false}, {"error", tr("Invalid move request.")}};
		}
		const auto moveItem = [](auto & values, size_t from, size_t insertion)
		{
			const size_t adjusted = insertion > from ? insertion - 1 : insertion;
			if(adjusted == from)
				return;
			auto value = std::move(values[from]);
			values.erase(values.begin() + from);
			values.insert(values.begin() + adjusted, std::move(value));
		};
		if(path.isEmpty() && targetPath.isEmpty())
		{
			const size_t insertion =
				static_cast<size_t>(targetGroupIndex) + (after ? 1 : 0);
			moveItem(
				resourceModel->resourceTreeGroups,
				static_cast<size_t>(groupIndex),
				insertion
			);
			changed = true;
		}
		else if(
			!path.isEmpty()
			&& !targetPath.isEmpty()
			&& groupIndex == targetGroupIndex
			&& samePathPrefix(path, targetPath)
		)
		{
			QVariantList parentPath = path.mid(0, path.size() - 1);
			std::vector<ResourceTreeFolder> * siblings =
				parentPath.isEmpty()
					? &resourceModel->resourceTreeGroups[groupIndex].folders
					: nullptr;
			if(!parentPath.isEmpty())
			{
				if(ResourceTreeFolder * parent = nodeForPath(groupIndex, parentPath))
					siblings = &parent->children;
			}
			if(siblings)
			{
				const size_t insertion =
					static_cast<size_t>(targetPath.back().toInt())
					+ (after ? 1 : 0);
				moveItem(
					*siblings,
					static_cast<size_t>(path.back().toInt()),
					insertion
				);
				changed = true;
			}
		}
		else if(!path.isEmpty())
		{
			QVariantList sourceParentPath = path.mid(0, path.size() - 1);
			std::vector<ResourceTreeFolder> * sourceParentChildren = nullptr;
			if(sourceParentPath.isEmpty())
			{
				sourceParentChildren =
					&resourceModel->resourceTreeGroups[groupIndex].folders;
			}
			else if(ResourceTreeFolder * sourceParent = nodeForPath(
				groupIndex,
				sourceParentPath
			))
			{
				sourceParentChildren = &sourceParent->children;
			}

			std::vector<ResourceTreeFolder> * targetParentChildren = nullptr;
			if(targetPath.isEmpty())
			{
				targetParentChildren =
					&resourceModel->resourceTreeGroups[targetGroupIndex].folders;
			}
			else if(ResourceTreeFolder * targetParent = nodeForPath(
				targetGroupIndex,
				targetPath
			))
			{
				targetParentChildren = &targetParent->children;
			}
			const int sourceIndex = path.back().toInt();
			if(
				groupIndex == targetGroupIndex
				&& targetPath.size() > path.size()
			)
			{
				bool targetInsideSource = true;
				for(int index = 0; index < path.size(); ++index)
				{
					if(path[index].toInt() != targetPath[index].toInt())
					{
						targetInsideSource = false;
						break;
					}
				}
				if(targetInsideSource)
				{
					status = 400;
					return {{"ok", false}, {"error", tr("A directory cannot be moved into itself.")}};
				}
			}
			if(
				sourceParentChildren
				&& targetParentChildren
				&& sourceIndex >= 0
				&& sourceIndex < static_cast<int>(sourceParentChildren->size())
				&& sourceParentChildren != targetParentChildren
			)
			{
				ResourceTreeFolder moved = std::move(
					(*sourceParentChildren)[sourceIndex]
				);
				sourceParentChildren->erase(
					sourceParentChildren->begin() + sourceIndex
				);
				targetParentChildren->push_back(std::move(moved));
				changed = true;
			}
		}
	}

	if(!changed)
	{
		status = 400;
		return {
			{"ok", false},
			{"error", tr("Unknown or invalid resource tree operation.")},
		};
	}

	refreshUnmappedResources();
	refreshGenerationExcludedResources();
	rebuildResourceTreeWidget();
	updateTreeSelectionStates();
	refreshGenerationStatus();
	for(const ResourcePath & resource : animationChangedResources)
	{
		const auto row = resourceModel->listedResourceRows.constFind(
			resourceCacheKey(resource)
		);
		if(row != resourceModel->listedResourceRows.constEnd())
			updateResourceTypeCell(row.value());
	}
	if(!animationChangedResources.empty())
		resourceTable->resizeColumnToContents(7);
	QString saveError;
	if(!writeResourceTree(saveError))
	{
		logGlobal->error(
			"Failed to save resource tree: %s",
			saveError.toStdString()
		);
		status = 500;
		return {
			{"ok", false},
			{"error", tr("Failed to save resource tree: %1").arg(saveError)},
		};
	}
	status = 200;
	return {
		{"ok", true},
		{"selectedIds", guiSelectedResourceIds()},
	};
}

QJsonObject HighResModDialog::guiResourceActionRequest(
	const QJsonObject & payload,
	int & status
)
{
	const QString command = payload.value("command").toString();
	const QString currentId = payload.value("currentId").toString();
	const auto current = guiResourceById(currentId);
	if(command == QStringLiteral("delete-generated"))
	{
		std::vector<ResourcePath> resources;
		if(payload.contains(QStringLiteral("ids")))
			resources = guiResourcesByIds(payload.value("ids").toArray());
		else if(current)
			resources.push_back(*current);
		if(resources.empty())
		{
			status = 404;
			return {{"ok", false}, {"error", tr("Resource was not found.")}};
		}
		resources.erase(
			std::remove_if(
				resources.begin(),
				resources.end(),
				[this](const ResourcePath & resource)
				{
					return generatedScaleMaskForResource(resource) == 0;
				}
			),
			resources.end()
		);
		if(resources.empty())
		{
			status = 409;
			return {
				{"ok", false},
				{"error", tr("The generated files cannot be deleted right now.")},
			};
		}
		if(
			selectionLocked
			|| deletionRunning
		)
		{
			status = 409;
			return {
				{"ok", false},
				{"error", tr("The generated files cannot be deleted right now.")},
			};
		}
		const int count = static_cast<int>(resources.size());
		deleteResources(resources, false);
		if(!deletionRunning)
		{
			status = 409;
			return {
				{"ok", false},
				{"error", tr("The generated files cannot be deleted right now.")},
			};
		}
		status = 200;
		return {{"ok", true}, {"started", true}, {"count", count}};
	}
	if(command == QStringLiteral("open-directory"))
	{
		if(!current)
		{
			status = 404;
			return {{"ok", false}, {"error", tr("Resource was not found.")}};
		}
		const std::vector<int> scales(
			HighResModGenerator::supportedScales.begin(),
			HighResModGenerator::supportedScales.end()
		);
		const auto generated = HighResModGenerator::generatedResourceInfo(
			*current,
			resourceModel->algorithmForResource(*current),
			scales,
			false,
			generatedModPathForSelection(
				resourceModel->algorithmForResource(*current)
			)
		);
		const QString directory = generated.targetDirectory.isEmpty()
			? generated.outputDirectory
			: generated.targetDirectory;
		if(directory.isEmpty())
		{
			status = 404;
			return {{"ok", false}, {"error", tr("No generated directory is available.")}};
		}
		revealInFileBrowser(directory);
		status = 200;
		return {{"ok", true}};
	}
	if(command == QStringLiteral("mapping"))
	{
		QMetaObject::invokeMethod(
			this,
			[this, current]()
			{
				openMappingSelection(current);
			},
			Qt::QueuedConnection
		);
		status = 200;
		return {{"ok", true}};
	}
	if(command == QStringLiteral("cutout"))
	{
		if(!current)
		{
			status = 404;
			return {{"ok", false}, {"error", tr("Resource was not found.")}};
		}
		const QString error = openCutoutBoundaryEditor(*current, 0, false);
		if(!error.isEmpty())
		{
			status = 500;
			return {{"ok", false}, {"error", error}};
		}
		status = 200;
		return {{"ok", true}};
	}

	status = 400;
	return {
		{"ok", false},
		{"error", tr("Unknown resource action.")},
	};
}
