/*
 * HighResResourceTreeData.cpp, part of VCMI engine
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
#include "../widgets/HighResWidgets.h"

#include "DefAnimationClassifier.h"

#include "../../../lib/VCMIDirs.h"
#include "../../../lib/filesystem/CArchiveLoader.h"
#include "../../../lib/filesystem/CZipLoader.h"
#include "../../../lib/filesystem/Filesystem.h"
#include "../../../lib/modding/ModScope.h"
#include "../../../vcmiqt/convpathqstring.h"

#include <atomic>
#include <cmath>
#include <limits>
#include <thread>

using namespace HighResUi;

namespace
{
struct PhysicalSource
{
	QString path;
	QString entry;
};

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

PhysicalSource builtinSource(const ResourcePath & resource)
{
	const ISimpleResourceLoader * loader =
		CResourceHandler::get(ModScope::scopeBuiltin());
	if(loader == nullptr)
		return {};

	const auto providers = loader->getResourcesWithName(resource);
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
	if(const auto * zip = dynamic_cast<const CZipLoader *>(provider))
	{
		return {
			relativeSourcePath(zip->getArchivePath()),
			QString::fromStdString(zip->getEntryName(resource)),
		};
	}
	if(const auto path = provider->getResourceName(resource))
		return {relativeSourcePath(*path), {}};
	return {};
}

QStringList physicalComponents(
	const PhysicalSource & source,
	const QString & activeSourceDirectory,
	bool dataSource
)
{
	QString path = QDir::cleanPath(QDir::fromNativeSeparators(source.path));
	if(path.isEmpty() || path == QStringLiteral("."))
		return {};

	QStringList components = path.split(
		QLatin1Char('/'),
		Qt::SkipEmptyParts
	);
	if(dataSource)
	{
		for(int index = 0; index < components.size(); ++index)
		{
			if(
				components[index].compare(
					QStringLiteral("Data"),
					Qt::CaseInsensitive
				) == 0
			)
			{
				components = components.mid(index + 1);
				break;
			}
		}
		if(source.entry.isEmpty() && !components.isEmpty())
			components.removeLast();
		return components;
	}

	int sourceRoot = -1;
	for(int index = components.size(); index > 0; --index)
	{
		if(
			components[index - 1].compare(
				activeSourceDirectory,
				Qt::CaseInsensitive
			) == 0
		)
		{
			sourceRoot = index - 1;
			break;
		}
	}

	QStringList relative = sourceRoot >= 0
		? components.mid(sourceRoot + 1)
		: components;
	relative.erase(
		std::remove_if(
			relative.begin(),
			relative.end(),
			[](const QString & component)
			{
				return component.compare(
					QStringLiteral("mods"),
					Qt::CaseInsensitive
				) == 0;
			}
		),
		relative.end()
	);
	if(
		!relative.isEmpty()
		&& relative.back().compare(
			QStringLiteral("content.zip"),
			Qt::CaseInsensitive
		) == 0
	)
	{
		relative.removeLast();
	}
	else if(source.entry.isEmpty() && !relative.isEmpty())
	{
		relative.removeLast();
	}
	return relative;
}

bool parseOptionalSeedValue(const QJsonValue & value, int & seedOut)
{
	if(!value.isDouble())
		return false;
	const double raw = value.toDouble(-2.0);
	if(
		!std::isfinite(raw)
		|| raw < -1.0
		|| raw > static_cast<double>(std::numeric_limits<int>::max())
		|| std::floor(raw) != raw
	)
	{
		return false;
	}
	seedOut = static_cast<int>(raw);
	return true;
}

bool parseOneBasedFrameKey(const QString & key, int & frameNumberOut)
{
	bool ok = false;
	const int parsed = key.toInt(&ok);
	if(!ok || parsed < 1)
		return false;
	frameNumberOut = parsed;
	return true;
}

constexpr int defaultRefineSeedValue = 42;
constexpr int defaultRefineStepsValue = 4;
constexpr double defaultRefineCfgValue = 1.0;
constexpr int defaultRefineResolutionValue = 640;
constexpr bool defaultRefineTiledValue = false;
constexpr int defaultRefineTileOverlapValue = 256;
constexpr int defaultRefineContextPaddingValue = 160;
constexpr int defaultRefineFeatherValue = 16;

bool parseRefineObject(
	const QJsonObject & object,
	HighResGeneration::ResourceRefineConfig & refineOut
)
{
	const QString prompt = object.value(QStringLiteral("prompt")).toString().trimmed();
	if(prompt.isEmpty())
		return false;
	refineOut = {};
	refineOut.prompt = prompt;
	if(object.contains(QStringLiteral("seed")))
	{
		int parsedSeed = defaultRefineSeedValue;
		if(!parseOptionalSeedValue(object.value(QStringLiteral("seed")), parsedSeed) || parsedSeed < 0)
			return false;
		refineOut.seed = parsedSeed;
	}
	if(object.contains(QStringLiteral("model")))
	{
		const QString model = object.value(QStringLiteral("model")).toString().trimmed();
		if(!model.isEmpty())
			refineOut.model = model;
	}
	if(object.contains(QStringLiteral("steps")) && object.value(QStringLiteral("steps")).isDouble())
	{
		const int steps = object.value(QStringLiteral("steps")).toInt(defaultRefineStepsValue);
		if(steps >= 1 && steps <= 30)
			refineOut.steps = steps;
	}
	if(object.contains(QStringLiteral("cfg")) && object.value(QStringLiteral("cfg")).isDouble())
	{
		const double cfg = object.value(QStringLiteral("cfg")).toDouble(defaultRefineCfgValue);
		if(std::isfinite(cfg) && cfg >= 0.0 && cfg <= 20.0)
			refineOut.cfg = cfg;
	}
	if(object.contains(QStringLiteral("resolution")) && object.value(QStringLiteral("resolution")).isDouble())
	{
		const int resolution = object.value(QStringLiteral("resolution")).toInt(defaultRefineResolutionValue);
		if(resolution >= 256 && resolution <= 1536)
			refineOut.resolution = resolution;
	}
	if(object.contains(QStringLiteral("tiled")) && object.value(QStringLiteral("tiled")).isBool())
		refineOut.tiled = object.value(QStringLiteral("tiled")).toBool(defaultRefineTiledValue);
	if(object.contains(QStringLiteral("tileOverlap")) && object.value(QStringLiteral("tileOverlap")).isDouble())
	{
		const int overlap = object.value(QStringLiteral("tileOverlap")).toInt(defaultRefineTileOverlapValue);
		if(overlap >= 0 && overlap <= 1024)
			refineOut.tileOverlap = overlap;
	}
	if(object.contains(QStringLiteral("contextPadding")) && object.value(QStringLiteral("contextPadding")).isDouble())
	{
		const int padding = object.value(QStringLiteral("contextPadding")).toInt(defaultRefineContextPaddingValue);
		if(padding >= 0 && padding <= 2048)
			refineOut.contextPadding = padding;
	}
	if(object.contains(QStringLiteral("feather")) && object.value(QStringLiteral("feather")).isDouble())
	{
		const int feather = object.value(QStringLiteral("feather")).toInt(defaultRefineFeatherValue);
		if(feather >= 0 && feather <= 256)
			refineOut.feather = feather;
	}
	if(object.contains(QStringLiteral("matting")) && object.value(QStringLiteral("matting")).isBool())
		refineOut.matting = object.value(QStringLiteral("matting")).toBool(false);
	if(object.contains(QStringLiteral("preserveColor")) && object.value(QStringLiteral("preserveColor")).isBool())
		refineOut.preserveColor = object.value(QStringLiteral("preserveColor")).toBool(false);
	if(object.contains(QStringLiteral("referenceImage")))
	{
		const QString referenceImage = object.value(QStringLiteral("referenceImage")).toString().trimmed();
		if(!referenceImage.isEmpty())
			refineOut.referenceImage = referenceImage;
	}
	if(object.contains(QStringLiteral("contours")) && object.value(QStringLiteral("contours")).isArray())
	{
		for(const QJsonValue & contourValue : object.value(QStringLiteral("contours")).toArray())
		{
			if(!contourValue.isObject())
				continue;
			const QJsonObject contourObj = contourValue.toObject();
			const QJsonArray pointsArray = contourObj.value(QStringLiteral("points")).toArray();
			HighResGeneration::RefineContour contour;
			contour.include = contourObj.value(QStringLiteral("include")).toBool(true);
			contour.points.reserve(static_cast<size_t>(pointsArray.size()));
			for(const QJsonValue & pointValue : pointsArray)
			{
				if(!pointValue.isArray())
					continue;
				const QJsonArray pair = pointValue.toArray();
				if(pair.size() != 2 || !pair.at(0).isDouble() || !pair.at(1).isDouble())
					continue;
				const double x = pair.at(0).toDouble();
				const double y = pair.at(1).toDouble();
				if(std::isfinite(x) && std::isfinite(y))
					contour.points.push_back(HighResGeneration::RefineContourPoint{x, y});
			}
			if(contour.points.size() >= 3)
				refineOut.contours.push_back(std::move(contour));
		}
	}
	return true;
}

QJsonObject serializeRefineObject(const HighResGeneration::ResourceRefineConfig & refine)
{
	QJsonObject object;
	object.insert(QStringLiteral("prompt"), refine.prompt);
	object.insert(QStringLiteral("seed"), refine.seed.value_or(defaultRefineSeedValue));
	if(refine.model != QStringLiteral("flux2-klein-4b") && !refine.model.isEmpty())
		object.insert(QStringLiteral("model"), refine.model);
	if(refine.steps.has_value() && *refine.steps != defaultRefineStepsValue)
		object.insert(QStringLiteral("steps"), *refine.steps);
	if(refine.cfg.has_value() && std::abs(*refine.cfg - defaultRefineCfgValue) > 1e-6)
		object.insert(QStringLiteral("cfg"), *refine.cfg);
	if(refine.resolution.has_value() && *refine.resolution != defaultRefineResolutionValue)
		object.insert(QStringLiteral("resolution"), *refine.resolution);
	if(refine.tiled.has_value() && *refine.tiled != defaultRefineTiledValue)
		object.insert(QStringLiteral("tiled"), *refine.tiled);
	if(refine.tileOverlap.has_value() && *refine.tileOverlap != defaultRefineTileOverlapValue)
		object.insert(QStringLiteral("tileOverlap"), *refine.tileOverlap);
	if(refine.contextPadding.has_value() && *refine.contextPadding != defaultRefineContextPaddingValue)
		object.insert(QStringLiteral("contextPadding"), *refine.contextPadding);
	if(refine.feather.has_value() && *refine.feather != defaultRefineFeatherValue)
		object.insert(QStringLiteral("feather"), *refine.feather);
	if(refine.matting.has_value() && *refine.matting)
		object.insert(QStringLiteral("matting"), *refine.matting);
	if(refine.preserveColor.has_value() && *refine.preserveColor)
		object.insert(QStringLiteral("preserveColor"), *refine.preserveColor);
	if(!refine.referenceImage.isEmpty())
		object.insert(QStringLiteral("referenceImage"), refine.referenceImage);
	if(!refine.contours.empty())
	{
		QJsonArray contoursArray;
		for(const HighResGeneration::RefineContour & contour : refine.contours)
		{
			if(contour.points.size() < 3)
				continue;
			QJsonArray pointsArray;
			for(const HighResGeneration::RefineContourPoint & point : contour.points)
				pointsArray.append(QJsonArray{point.x, point.y});
			contoursArray.append(QJsonObject{
				{QStringLiteral("include"), contour.include},
				{QStringLiteral("points"), pointsArray},
			});
		}
		if(!contoursArray.isEmpty())
			object.insert(QStringLiteral("contours"), contoursArray);
	}
	return object;
}

bool parseEdgeFeatherObject(
	const QJsonObject & object,
	HighResGeneration::ResourceEdgeFeatherConfig & featherOut
)
{
	featherOut = {};
	if(object.contains(QStringLiteral("width")) && object.value(QStringLiteral("width")).isDouble())
	{
		const double width = object.value(QStringLiteral("width")).toDouble(2.0);
		if(std::isfinite(width) && width >= 0.5 && width <= 32.0)
			featherOut.width = width;
	}
	if(object.contains(QStringLiteral("background")))
	{
		const QString background = object.value(QStringLiteral("background")).toString().trimmed();
		if(!background.isEmpty())
			featherOut.background = background;
	}
	if(object.contains(QStringLiteral("offsetX")) && object.value(QStringLiteral("offsetX")).isDouble())
		featherOut.offsetX = object.value(QStringLiteral("offsetX")).toInt();
	if(object.contains(QStringLiteral("offsetY")) && object.value(QStringLiteral("offsetY")).isDouble())
		featherOut.offsetY = object.value(QStringLiteral("offsetY")).toInt();
	if(object.contains(QStringLiteral("contours")) && object.value(QStringLiteral("contours")).isArray())
	{
		for(const QJsonValue & contourValue : object.value(QStringLiteral("contours")).toArray())
		{
			if(!contourValue.isObject())
				continue;
			const QJsonObject contourObj = contourValue.toObject();
			const QJsonArray pointsArray = contourObj.value(QStringLiteral("points")).toArray();
			HighResGeneration::RefineContour contour;
			contour.include = contourObj.value(QStringLiteral("include")).toBool(true);
			contour.points.reserve(static_cast<size_t>(pointsArray.size()));
			for(const QJsonValue & pointValue : pointsArray)
			{
				if(!pointValue.isArray())
					continue;
				const QJsonArray pair = pointValue.toArray();
				if(pair.size() != 2 || !pair.at(0).isDouble() || !pair.at(1).isDouble())
					continue;
				const double x = pair.at(0).toDouble();
				const double y = pair.at(1).toDouble();
				if(std::isfinite(x) && std::isfinite(y))
					contour.points.push_back(HighResGeneration::RefineContourPoint{x, y});
			}
			if(contour.points.size() >= 3)
				featherOut.contours.push_back(std::move(contour));
		}
	}
	return !featherOut.empty();
}

QJsonObject serializeEdgeFeatherObject(
	const HighResGeneration::ResourceEdgeFeatherConfig & feather
)
{
	QJsonObject object;
	object.insert(QStringLiteral("width"), feather.width);
	if(!feather.background.isEmpty())
		object.insert(QStringLiteral("background"), feather.background);
	if(feather.offsetX.has_value())
		object.insert(QStringLiteral("offsetX"), *feather.offsetX);
	if(feather.offsetY.has_value())
		object.insert(QStringLiteral("offsetY"), *feather.offsetY);
	if(!feather.contours.empty())
	{
		QJsonArray contoursArray;
		for(const HighResGeneration::RefineContour & contour : feather.contours)
		{
			if(contour.points.size() < 3)
				continue;
			QJsonArray pointsArray;
			for(const HighResGeneration::RefineContourPoint & point : contour.points)
				pointsArray.append(QJsonArray{point.x, point.y});
			contoursArray.append(QJsonObject{
				{QStringLiteral("include"), contour.include},
				{QStringLiteral("points"), pointsArray},
			});
		}
		if(!contoursArray.isEmpty())
			object.insert(QStringLiteral("contours"), contoursArray);
	}
	return object;
}

bool parseProcessingObject(
	const QJsonObject & object,
	HighResGeneration::ResourceProcessingConfig & out
)
{
	if(object.isEmpty())
		return false;
	HighResGeneration::ResourceProcessingConfig cfg;
	if(object.value(QStringLiteral("quantization")).isObject())
	{
		const QJsonObject q = object.value(QStringLiteral("quantization")).toObject();
		const QString mode = q.value(QStringLiteral("mode"))
			.toString(QStringLiteral("source"))
			.trimmed()
			.toLower();
		if(mode != QStringLiteral("source")
			&& mode != QStringLiteral("fixed")
			&& mode != QStringLiteral("none"))
			return false;
		const int bits = q.value(QStringLiteral("bits")).toInt(8);
		if(bits < 1 || bits > 8)
			return false;
		cfg.quantizationMode = mode;
		cfg.quantizationBits = bits;
	}
	if(object.value(QStringLiteral("denoise")).isObject())
	{
		const QJsonObject d = object.value(QStringLiteral("denoise")).toObject();
		cfg.denoiseEnabled = d.value(QStringLiteral("enabled")).toBool(false);
		const int radius = d.value(QStringLiteral("radius")).toInt(2);
		if(radius < 0 || radius > 8)
			return false;
		const double spatial = d.value(QStringLiteral("spatialSigma")).toDouble(1.8);
		const double color = d.value(QStringLiteral("colorSigma")).toDouble(18.0);
		if(!std::isfinite(spatial) || spatial <= 0.0 || spatial > 50.0)
			return false;
		if(!std::isfinite(color) || color <= 0.0 || color > 255.0)
			return false;
		cfg.denoiseRadius = radius;
		cfg.denoiseSpatialSigma = spatial;
		cfg.denoiseColorSigma = color;
	}
	out = cfg;
	return true;
}

QJsonObject serializeProcessingObject(
	const HighResGeneration::ResourceProcessingConfig & cfg
)
{
	return QJsonObject{
		{QStringLiteral("quantization"), QJsonObject{
			{QStringLiteral("mode"), cfg.quantizationMode},
			{QStringLiteral("bits"), cfg.quantizationBits},
		}},
		{QStringLiteral("denoise"), QJsonObject{
			{QStringLiteral("enabled"), cfg.denoiseEnabled},
			{QStringLiteral("radius"), cfg.denoiseRadius},
			{QStringLiteral("spatialSigma"), std::round(cfg.denoiseSpatialSigma * 100.0) / 100.0},
			{QStringLiteral("colorSigma"), std::round(cfg.denoiseColorSigma * 100.0) / 100.0},
		}},
	};
}
}

QString HighResModDialog::resourceTreePath() const
{
	return QDir(sourceConfigDirectory(
		selectedSourceModId(),
		selectedConfigName()
	))
		.filePath(QStringLiteral("category.json"));
}

QString HighResModDialog::processingDirectoryPath() const
{
	return sourceConfigProcessingDirectory(
		selectedSourceModId(),
		selectedConfigName()
	);
}

void HighResModDialog::syncProcessingBindingsFromProfiles()
{
	std::function<void(ResourceTreeFolder &)> clearFolder;
	clearFolder = [&clearFolder](ResourceTreeFolder & folder)
	{
		folder.processing.reset();
		folder.processingProfileName.clear();
		for(ResourceTreeFolder & child : folder.children)
			clearFolder(child);
	};
	for(ResourceTreeGroup & group : resourceModel->resourceTreeGroups)
	{
		group.processing.reset();
		group.processingProfileName.clear();
		for(ResourceTreeFolder & folder : group.folders)
			clearFolder(folder);
	}
	resourceModel->resourceProcessingOverrides.clear();
	resourceModel->resourceProcessingProfileNames.clear();

	for(const auto & profile : resourceModel->processingProfiles)
	{
		for(const QStringList & folderPath : profile.folders)
		{
			if(folderPath.isEmpty())
				continue;
			const QString & groupName = folderPath.at(0);
			auto groupIt = std::find_if(
				resourceModel->resourceTreeGroups.begin(),
				resourceModel->resourceTreeGroups.end(),
				[&groupName](const ResourceTreeGroup & g)
				{
					return !g.virtualGroup && g.name == groupName;
				}
			);
			if(groupIt == resourceModel->resourceTreeGroups.end())
				continue;
			if(folderPath.size() == 1)
			{
				groupIt->processing = profile.config;
				groupIt->processingProfileName = profile.name;
				continue;
			}
			ResourceTreeFolder * folder = nullptr;
			std::vector<ResourceTreeFolder> * children = &groupIt->folders;
			for(int i = 1; i < folderPath.size(); ++i)
			{
				const QString & seg = folderPath.at(i);
				auto it = std::find_if(
					children->begin(),
					children->end(),
					[&seg](const ResourceTreeFolder & f)
					{
						return f.name == seg;
					}
				);
				if(it == children->end())
				{
					folder = nullptr;
					break;
				}
				folder = &(*it);
				children = &folder->children;
			}
			if(folder != nullptr)
			{
				folder->processing = profile.config;
				folder->processingProfileName = profile.name;
			}
		}
		for(const ResourcePath & resource : profile.resources)
		{
			resourceModel->resourceProcessingOverrides.insert_or_assign(
				resource,
				profile.config
			);
			resourceModel->resourceProcessingProfileNames.insert_or_assign(
				resource,
				profile.name
			);
		}
	}
}

void HighResModDialog::loadProcessingProfiles()
{
	resourceModel->processingProfiles.clear();
	QHash<QString, ResourcePath> catalogLookup;
	for(const auto & categoryResources : resourceModel->resourceCatalog)
	{
		for(const ResourcePath & resource : categoryResources.second)
			catalogLookup.insert(resourceCacheKey(resource), resource);
	}

	const auto loadOneProfile = [&catalogLookup](
		const QString & filePath,
		const QString & profileName,
		HighResResourceModel::ProcessingProfile & out
	) -> bool
	{
		QFile file(filePath);
		if(!file.open(QIODevice::ReadOnly))
			return false;
		QJsonParseError parseError;
		const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
		if(parseError.error != QJsonParseError::NoError || !doc.isObject())
		{
			logGlobal->warn(
				"HD processing profile: invalid JSON in %s: %s",
				filePath.toStdString(),
				parseError.errorString().toStdString()
			);
			return false;
		}
		const QJsonObject root = doc.object();
		HighResGeneration::ResourceProcessingConfig parsed;
		if(!parseProcessingObject(root, parsed))
		{
			parsed.quantizationMode = QStringLiteral("none");
			parsed.quantizationBits = 8;
			parsed.denoiseEnabled = false;
		}

		out = {};
		out.name = profileName;
		out.filePath = QDir::cleanPath(filePath);
		if(root.contains(QStringLiteral("default")))
			out.isDefault = root.value(QStringLiteral("default")).toBool(false);
		else
			out.isDefault = profileName.compare(QStringLiteral("processing"), Qt::CaseInsensitive) == 0;
		out.config = std::move(parsed);

		const QJsonArray folderEntries = root.value(QStringLiteral("folders")).toArray();
		for(const QJsonValue & val : folderEntries)
		{
			QStringList pathParts;
			if(val.isArray())
			{
				for(const QJsonValue & seg : val.toArray())
				{
					const QString s = seg.toString().trimmed();
					if(!s.isEmpty())
						pathParts.push_back(s);
				}
			}
			else if(val.isObject())
			{
				for(const QJsonValue & seg : val.toObject().value(QStringLiteral("path")).toArray())
				{
					const QString s = seg.toString().trimmed();
					if(!s.isEmpty())
						pathParts.push_back(s);
				}
			}
			if(!pathParts.isEmpty()
				&& std::find(out.folders.begin(), out.folders.end(), pathParts) == out.folders.end())
			{
				out.folders.push_back(std::move(pathParts));
			}
		}

		const QJsonArray resourceEntries = root.value(QStringLiteral("resources")).toArray();
		for(const QJsonValue & val : resourceEntries)
		{
			const QJsonObject entry = val.toObject();
			const QString resourceName = entry.value(QStringLiteral("name")).toString();
			const int resourceType = entry.value(QStringLiteral("type")).toInt(-1);
			if(resourceName.isEmpty()
				|| resourceType < static_cast<int>(EResType::TEXT)
				|| resourceType > static_cast<int>(EResType::UNDEFINED))
			{
				continue;
			}
			const ResourcePath requested(
				resourceName.toStdString(),
				static_cast<EResType>(resourceType)
			);
			const auto found = catalogLookup.constFind(resourceCacheKey(requested));
			if(found != catalogLookup.constEnd()
				&& std::find(out.resources.begin(), out.resources.end(), found.value()) == out.resources.end())
			{
				out.resources.push_back(found.value());
			}
		}
		return true;
	};

	const QDir procDir(processingDirectoryPath());
	bool sawProcessingNamed = false;
	if(procDir.exists())
	{
		const QFileInfoList files = procDir.entryInfoList(
			{QStringLiteral("*.json")},
			QDir::Files,
			QDir::Name | QDir::IgnoreCase
		);
		for(const QFileInfo & fi : files)
		{
			const QString stem = fi.completeBaseName();
			if(stem.compare(QStringLiteral("overrides"), Qt::CaseInsensitive) == 0)
				continue;
			HighResResourceModel::ProcessingProfile profile;
			if(loadOneProfile(fi.absoluteFilePath(), stem, profile))
			{
				if(stem.compare(QStringLiteral("processing"), Qt::CaseInsensitive) == 0)
					sawProcessingNamed = true;
				resourceModel->processingProfiles.push_back(std::move(profile));
			}
		}
	}

	if(!sawProcessingNamed)
	{
		const QString legacyRootProcessing = QDir(
			sourceConfigDirectory(selectedSourceModId(), selectedConfigName())
		).filePath(QStringLiteral("processing.json"));
		if(QFileInfo(legacyRootProcessing).isFile())
		{
			HighResResourceModel::ProcessingProfile legacyProfile;
			if(loadOneProfile(legacyRootProcessing, QStringLiteral("processing"), legacyProfile))
			{
				legacyProfile.filePath = sourceConfigProcessingProfilePath(
					selectedSourceModId(),
					selectedConfigName(),
					QStringLiteral("processing")
				);
				resourceModel->processingProfiles.push_back(std::move(legacyProfile));
			}
		}
	}

	// Ensure at most one default profile.
	bool seenDefault = false;
	for(auto & profile : resourceModel->processingProfiles)
	{
		if(profile.isDefault)
		{
			if(seenDefault)
				profile.isDefault = false;
			else
				seenDefault = true;
		}
	}

	if(!resourceModel->processingProfiles.empty())
		syncProcessingBindingsFromProfiles();
}

bool HighResModDialog::writeProcessingProfile(
	const HighResResourceModel::ProcessingProfile & profile,
	QString & error
)
{
	const QString path = sourceConfigProcessingProfilePath(
		selectedSourceModId(),
		selectedConfigName(),
		profile.name
	);
	if(path.isEmpty())
	{
		error = tr("Invalid post-processing configuration name.");
		return false;
	}

	QJsonObject root = serializeProcessingObject(profile.config);
	if(profile.isDefault
		|| profile.name.compare(QStringLiteral("processing"), Qt::CaseInsensitive) == 0)
	{
		root.insert(QStringLiteral("default"), profile.isDefault);
	}

	if(!profile.folders.empty())
	{
		std::vector<QStringList> sortedFolders = profile.folders;
		std::sort(sortedFolders.begin(), sortedFolders.end());
		sortedFolders.erase(
			std::unique(sortedFolders.begin(), sortedFolders.end()),
			sortedFolders.end()
		);
		QJsonArray foldersArray;
		for(const QStringList & folderPath : sortedFolders)
		{
			QJsonArray pathJson;
			for(const QString & seg : folderPath)
				pathJson.append(seg);
			foldersArray.append(pathJson);
		}
		root.insert(QStringLiteral("folders"), foldersArray);
	}

	if(!profile.resources.empty())
	{
		std::vector<std::pair<QString, ResourcePath>> sortedResources;
		sortedResources.reserve(profile.resources.size());
		for(const ResourcePath & res : profile.resources)
		{
			sortedResources.emplace_back(
				QString::fromStdString(res.getOriginalName()).toUpper(),
				res
			);
		}
		std::sort(
			sortedResources.begin(),
			sortedResources.end(),
			[](const auto & lhs, const auto & rhs)
			{
				if(lhs.first != rhs.first)
					return lhs.first < rhs.first;
				return static_cast<int>(lhs.second.getType())
					< static_cast<int>(rhs.second.getType());
			}
		);
		QJsonArray resourcesArray;
		for(const auto & [name, res] : sortedResources)
		{
			resourcesArray.append(QJsonObject{
				{QStringLiteral("name"), name},
				{QStringLiteral("type"), static_cast<int>(res.getType())},
			});
		}
		root.insert(QStringLiteral("resources"), resourcesArray);
	}

	QDir().mkpath(QFileInfo(path).absolutePath());
	QSaveFile file(path);
	const QByteArray serialized =
		QJsonDocument(root).toJson(QJsonDocument::Indented);
	if(
		!file.open(QIODevice::WriteOnly)
		|| file.write(serialized) != serialized.size()
		|| !file.commit()
	)
	{
		const QString detail = file.errorString();
		error = detail.isEmpty()
			? tr("Could not write %1.").arg(path)
			: tr("Could not write %1: %2").arg(path, detail);
		return false;
	}
	return true;
}

bool HighResModDialog::writeAllProcessingProfiles(QString & error)
{
	// Keep each profile's folder paths synchronized with current resource tree names.
	QHash<QString, std::vector<QStringList>> foldersByProfile;
	std::function<void(const ResourceTreeFolder &, QStringList &)> collectFolder;
	collectFolder = [&collectFolder, &foldersByProfile](
		const ResourceTreeFolder & node,
		QStringList & pathParts
	)
	{
		pathParts.push_back(node.name);
		if(!node.processingProfileName.isEmpty())
			foldersByProfile[node.processingProfileName.toLower()].push_back(pathParts);
		for(const ResourceTreeFolder & child : node.children)
			collectFolder(child, pathParts);
		pathParts.pop_back();
	};
	for(const ResourceTreeGroup & group : resourceModel->resourceTreeGroups)
	{
		if(group.virtualGroup)
			continue;
		QStringList pathParts{group.name};
		if(!group.processingProfileName.isEmpty())
			foldersByProfile[group.processingProfileName.toLower()].push_back(pathParts);
		for(const ResourceTreeFolder & folder : group.folders)
			collectFolder(folder, pathParts);
	}

	for(auto & profile : resourceModel->processingProfiles)
	{
		const auto it = foldersByProfile.constFind(profile.name.toLower());
		const std::vector<QStringList> nextFolders =
			it != foldersByProfile.constEnd() ? it.value() : std::vector<QStringList>{};
		if(profile.folders != nextFolders)
		{
			profile.folders = nextFolders;
			if(!writeProcessingProfile(profile, error))
				return false;
		}
	}
	return true;
}

bool HighResModDialog::assignFolderProcessingProfile(
	const QStringList & folderPath,
	const QString & profileName,
	QString & error
)
{
	if(folderPath.isEmpty())
	{
		error = tr("Invalid folder path.");
		return false;
	}
	QSet<int> dirtyIndices;
	int targetIndex = -1;
	for(int i = 0; i < static_cast<int>(resourceModel->processingProfiles.size()); ++i)
	{
		auto & profile = resourceModel->processingProfiles[i];
		const bool isTarget = !profileName.isEmpty()
			&& profile.name.compare(profileName, Qt::CaseInsensitive) == 0;
		if(isTarget)
			targetIndex = i;
		auto it = std::find(profile.folders.begin(), profile.folders.end(), folderPath);
		if(it != profile.folders.end() && !isTarget)
		{
			profile.folders.erase(it);
			dirtyIndices.insert(i);
		}
	}
	if(!profileName.isEmpty())
	{
		if(targetIndex < 0)
		{
			error = tr("Post-processing configuration \"%1\" was not found.").arg(profileName);
			return false;
		}
		auto & target = resourceModel->processingProfiles[targetIndex];
		if(std::find(target.folders.begin(), target.folders.end(), folderPath) == target.folders.end())
		{
			target.folders.push_back(folderPath);
			dirtyIndices.insert(targetIndex);
		}
	}
	for(int idx : dirtyIndices)
	{
		if(!writeProcessingProfile(resourceModel->processingProfiles[idx], error))
			return false;
	}
	syncProcessingBindingsFromProfiles();
	return true;
}

bool HighResModDialog::assignResourcesProcessingProfile(
	const std::vector<ResourcePath> & resources,
	const QString & profileName,
	QString & error
)
{
	if(resources.empty())
		return true;
	QSet<int> dirtyIndices;
	int targetIndex = -1;
	for(int i = 0; i < static_cast<int>(resourceModel->processingProfiles.size()); ++i)
	{
		auto & profile = resourceModel->processingProfiles[i];
		const bool isTarget = !profileName.isEmpty()
			&& profile.name.compare(profileName, Qt::CaseInsensitive) == 0;
		if(isTarget)
			targetIndex = i;
		if(!isTarget)
		{
			const size_t before = profile.resources.size();
			profile.resources.erase(
				std::remove_if(
					profile.resources.begin(),
					profile.resources.end(),
					[&resources](const ResourcePath & existing)
					{
						return std::find(resources.begin(), resources.end(), existing) != resources.end();
					}
				),
				profile.resources.end()
			);
			if(profile.resources.size() != before)
				dirtyIndices.insert(i);
		}
	}
	if(!profileName.isEmpty())
	{
		if(targetIndex < 0)
		{
			error = tr("Post-processing configuration \"%1\" was not found.").arg(profileName);
			return false;
		}
		auto & target = resourceModel->processingProfiles[targetIndex];
		for(const ResourcePath & res : resources)
		{
			if(std::find(target.resources.begin(), target.resources.end(), res) == target.resources.end())
			{
				target.resources.push_back(res);
				dirtyIndices.insert(targetIndex);
			}
		}
	}
	for(int idx : dirtyIndices)
	{
		if(!writeProcessingProfile(resourceModel->processingProfiles[idx], error))
			return false;
	}
	syncProcessingBindingsFromProfiles();
	return true;
}



bool HighResModDialog::loadResourceTree()
{
	resourceModel->resourceAnimationOverrides.clear();
	resourceModel->resourceSeedOverrides.clear();
	resourceModel->resourceRefineOverrides.clear();
	resourceModel->resourceEdgeFeatherOverrides.clear();
	resourceModel->resourceProcessingOverrides.clear();
	const QString path = resourceTreePath();
	QFile file(path);
	QString legacyPath;
	if(
		!file.exists()
		&& isDataSourceSelected()
		&& selectedConfigName().compare(
			QStringLiteral("Real-ESRGAN"),
			Qt::CaseInsensitive
		) == 0
	)
	{
		legacyPath = QDir(QCoreApplication::applicationDirPath())
			.filePath(QStringLiteral("config/highres-resource-tree.json"));
		if(QFileInfo::exists(legacyPath))
			file.setFileName(legacyPath);
	}
	if(!file.exists())
		return false;
	if(!file.open(QIODevice::ReadOnly))
	{
		logGlobal->warn("HD resource tree: failed to open %s", file.fileName().toStdString());
		return false;
	}

	const QByteArray data = file.readAll();
	file.close();
	QJsonParseError parseError;
	const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);
	if(parseError.error != QJsonParseError::NoError || !document.isObject())
	{
		logGlobal->warn(
			"HD resource tree: invalid JSON in %s: %s",
			file.fileName().toStdString(),
			parseError.errorString().toStdString()
		);
		return false;
	}
	const QJsonObject rootObject = document.object();
	const bool rootFormat = rootObject.value("dirs").isArray();
	const QJsonArray groupValues = rootFormat
		? rootObject.value("dirs").toArray()
		: rootObject.value("groups").toArray();
	if(groupValues.isEmpty() && !rootObject.value("files").isArray())
		return false;

	QHash<QString, ResourcePath> catalogLookup;
	for(const auto & categoryResources : resourceModel->resourceCatalog)
	{
		for(const ResourcePath & resource : categoryResources.second)
			catalogLookup.insert(resourceCacheKey(resource), resource);
	}

	std::vector<ResourceTreeGroup> loadedGroups;
	std::vector<ResourcePath> loadedRootFiles;
	QSet<QString> assignedResources;
	const auto loadFiles = [this, &catalogLookup, &assignedResources](
		const QJsonArray & fileValues,
		std::vector<ResourcePath> & files,
		const QString & ownerName
	)
	{
		for(const QJsonValue & fileValue : fileValues)
		{
			const QJsonObject fileObject = fileValue.toObject();
			const QString resourceName = fileObject.value("name").toString();
			const int resourceType = fileObject.value("type").toInt(-1);
			if(resourceName.isEmpty()
			   || resourceType < static_cast<int>(EResType::TEXT)
			   || resourceType > static_cast<int>(EResType::UNDEFINED))
			{
				logGlobal->warn(
					"HD resource tree: skipped invalid file entry in %s",
					ownerName.toStdString()
				);
				continue;
			}

			const ResourcePath requestedResource(resourceName.toStdString(), static_cast<EResType>(resourceType));
			const QString key = resourceCacheKey(requestedResource);
			const auto resource = catalogLookup.constFind(key);
			if(resource == catalogLookup.constEnd())
			{
				logGlobal->warn(
					"HD resource tree: skipped missing resource %s in %s",
					resourceName.toStdString(),
					ownerName.toStdString()
				);
				continue;
			}
			if(assignedResources.contains(key))
			{
				logGlobal->warn(
					"HD resource tree: skipped duplicate resource %s in %s",
					resourceName.toStdString(),
					ownerName.toStdString()
				);
				continue;
			}
			assignedResources.insert(key);
			const QString reference = fileObject.value("reference").toString().trimmed();
			if(!reference.isEmpty())
				resourceModel->resourceReferences.insert(key, reference);
			if(fileObject.value("animation").isBool())
			{
				resourceModel->resourceAnimationOverrides.insert_or_assign(
					resource.value(),
					fileObject.value("animation").toBool()
				);
			}
			HighResGeneration::ResourceSeedConfig seedConfig;
			if(fileObject.contains(QStringLiteral("seed")))
			{
				int parsedSeed = -1;
				if(parseOptionalSeedValue(fileObject.value(QStringLiteral("seed")), parsedSeed))
				{
					if(parsedSeed >= 0)
						seedConfig.seed = parsedSeed;
				}
				else
				{
					logGlobal->warn(
						"HD resource tree: ignored invalid seed for %s in %s",
						resourceName.toStdString(),
						ownerName.toStdString()
					);
				}
			}
			if(fileObject.value(QStringLiteral("frameSeeds")).isObject())
			{
				const QJsonObject frameSeedsObject =
					fileObject.value(QStringLiteral("frameSeeds")).toObject();
				for(auto it = frameSeedsObject.constBegin(); it != frameSeedsObject.constEnd(); ++it)
				{
					int frameNumber = 0;
					int parsedSeed = -1;
					if(parseOneBasedFrameKey(it.key(), frameNumber)
						&& parseOptionalSeedValue(it.value(), parsedSeed)
						&& parsedSeed >= 0)
					{
						seedConfig.frameSeeds[frameNumber] = parsedSeed;
					}
					else
					{
						logGlobal->warn(
							"HD resource tree: ignored invalid frameSeeds[%s] for %s in %s",
							it.key().toStdString(),
							resourceName.toStdString(),
							ownerName.toStdString()
						);
					}
				}
			}
			if(!seedConfig.empty())
			{
				resourceModel->resourceSeedOverrides.insert_or_assign(
					resource.value(),
					std::move(seedConfig)
				);
			}
			HighResGeneration::ResourcePostRefineConfig refineConfig;
			if(fileObject.value(QStringLiteral("refine")).isObject())
			{
				HighResGeneration::ResourceRefineConfig parsedRefine;
				if(parseRefineObject(fileObject.value(QStringLiteral("refine")).toObject(), parsedRefine))
				{
					refineConfig.refine = std::move(parsedRefine);
				}
				else
				{
					logGlobal->warn(
						"HD resource tree: ignored invalid refine for %s in %s",
						resourceName.toStdString(),
						ownerName.toStdString()
					);
				}
			}
			if(fileObject.value(QStringLiteral("frameRefines")).isObject())
			{
				const QJsonObject frameRefinesObject =
					fileObject.value(QStringLiteral("frameRefines")).toObject();
				for(auto it = frameRefinesObject.constBegin(); it != frameRefinesObject.constEnd(); ++it)
				{
					int frameNumber = 0;
					HighResGeneration::ResourceRefineConfig parsedRefine;
					if(parseOneBasedFrameKey(it.key(), frameNumber)
						&& it.value().isObject()
						&& parseRefineObject(it.value().toObject(), parsedRefine))
					{
						refineConfig.frameRefines[frameNumber] = std::move(parsedRefine);
					}
					else
					{
						logGlobal->warn(
							"HD resource tree: ignored invalid frameRefines[%s] for %s in %s",
							it.key().toStdString(),
							resourceName.toStdString(),
							ownerName.toStdString()
						);
					}
				}
			}
			if(!refineConfig.empty())
			{
				resourceModel->resourceRefineOverrides.insert_or_assign(
					resource.value(),
					std::move(refineConfig)
				);
			}
			HighResGeneration::ResourceEdgeFeatherOverrides edgeFeatherConfig;
			if(fileObject.value(QStringLiteral("edgeFeather")).isObject())
			{
				HighResGeneration::ResourceEdgeFeatherConfig parsedFeather;
				if(parseEdgeFeatherObject(fileObject.value(QStringLiteral("edgeFeather")).toObject(), parsedFeather))
				{
					edgeFeatherConfig.edgeFeather = std::move(parsedFeather);
				}
				else
				{
					logGlobal->warn(
						"HD resource tree: ignored invalid edgeFeather for %s in %s",
						resourceName.toStdString(),
						ownerName.toStdString()
					);
				}
			}
			if(fileObject.value(QStringLiteral("frameEdgeFeathers")).isObject())
			{
				const QJsonObject frameFeathersObject =
					fileObject.value(QStringLiteral("frameEdgeFeathers")).toObject();
				for(auto it = frameFeathersObject.constBegin(); it != frameFeathersObject.constEnd(); ++it)
				{
					int frameNumber = 0;
					HighResGeneration::ResourceEdgeFeatherConfig parsedFeather;
					if(parseOneBasedFrameKey(it.key(), frameNumber)
						&& it.value().isObject()
						&& parseEdgeFeatherObject(it.value().toObject(), parsedFeather))
					{
						edgeFeatherConfig.frameEdgeFeathers[frameNumber] = std::move(parsedFeather);
					}
					else
					{
						logGlobal->warn(
							"HD resource tree: ignored invalid frameEdgeFeathers[%s] for %s in %s",
							it.key().toStdString(),
							resourceName.toStdString(),
							ownerName.toStdString()
						);
					}
				}
			}
			if(!edgeFeatherConfig.empty())
			{
				resourceModel->resourceEdgeFeatherOverrides.insert_or_assign(
					resource.value(),
					std::move(edgeFeatherConfig)
				);
			}
			if(fileObject.value(QStringLiteral("processing")).isObject())
			{
				HighResGeneration::ResourceProcessingConfig parsedProcessing;
				if(parseProcessingObject(
					fileObject.value(QStringLiteral("processing")).toObject(),
					parsedProcessing
				))
				{
					resourceModel->resourceProcessingOverrides.insert_or_assign(
						resource.value(),
						std::move(parsedProcessing)
					);
				}
				else
				{
					logGlobal->warn(
						"HD resource tree: ignored invalid processing for %s in %s",
						resourceName.toStdString(),
						ownerName.toStdString()
					);
				}
			}
			files.push_back(resource.value());
		}
	};

	const auto loadAlgorithm = [this](
		const QJsonObject & object,
		HighResModGenerator::EAlgorithm & algorithm,
		bool & skipGeneration
	)
	{
		const QString algorithmKey = object.value("algorithm").toString().trimmed();
		algorithm = algorithmFromTreeKey(
			algorithmKey,
			HighResModGenerator::EAlgorithm::REALESRGAN
		);
		skipGeneration = object.value("skipGeneration").toBool(false)
			|| algorithmKey.compare(QStringLiteral("none"), Qt::CaseInsensitive) == 0
			|| algorithmKey.compare(QStringLiteral("xsrz"), Qt::CaseInsensitive) == 0
			|| algorithmKey.compare(QStringLiteral("xbrz"), Qt::CaseInsensitive) == 0;
		if(!skipGeneration
			&& algorithm != HighResModGenerator::EAlgorithm::REALESRGAN
			&& schemeManager->schemeForAlgorithm(algorithm) == nullptr)
		{
			logGlobal->warn(
				"HD resource tree: replacing removed model scheme '%s' with Real-ESRGAN x4plus",
				algorithmKey.toStdString()
			);
			algorithm = HighResModGenerator::EAlgorithm::REALESRGAN;
		}
	};

	const auto childDirectories = [](const QJsonObject & object)
	{
		if(object.value("dirs").isArray())
			return object.value("dirs").toArray();
		if(object.value("folders").isArray())
			return object.value("folders").toArray();
		return object.value("children").toArray();
	};

	std::function<bool(
		const QJsonObject &,
		ResourceTreeFolder &,
		const QString &,
		int
	)> loadNode;
	loadNode = [this, &loadNode, &loadFiles, &loadAlgorithm, &childDirectories](
		const QJsonObject & nodeObject,
		ResourceTreeFolder & node,
		const QString & parentName,
		int depth
	)
	{
		node.name = nodeObject.value("name").toString().trimmed();
		if(node.name.isEmpty())
		{
			logGlobal->warn("HD resource tree: skipped a node without a name in %s", parentName.toStdString());
			return false;
		}
		if(isReservedResourceTreeName(node.name))
			return false;
		node.marked = nodeObject.value("marked").toBool(false);
		loadAlgorithm(nodeObject, node.algorithm, node.skipGeneration);
		if(nodeObject.value(QStringLiteral("processing")).isObject())
		{
			HighResGeneration::ResourceProcessingConfig parsedProcessing;
			if(parseProcessingObject(
				nodeObject.value(QStringLiteral("processing")).toObject(),
				parsedProcessing
			))
			{
				node.processing = std::move(parsedProcessing);
			}
		}
		loadFiles(nodeObject.value("files").toArray(), node.files, node.name);
		const QJsonArray directories = childDirectories(nodeObject);
		for(const QJsonValue & childValue : directories)
		{
			ResourceTreeFolder child;
			if(loadNode(childValue.toObject(), child, node.name, depth + 1))
				node.children.push_back(std::move(child));
		}
		return true;
	};

	resourceModel->resourceTreeRootName = rootFormat
		? rootObject.value("name").toString(tr("Root directory"))
		: tr("Root directory");
	if(resourceModel->resourceTreeRootName.trimmed().isEmpty())
		resourceModel->resourceTreeRootName = tr("Root directory");
	if(rootFormat)
	{
		loadFiles(
			rootObject.value("files").toArray(),
			loadedRootFiles,
			resourceModel->resourceTreeRootName
		);
	}

	for(const QJsonValue & groupValue : groupValues)
	{
		const QJsonObject groupObject = groupValue.toObject();
		const QString groupName = groupObject.value("name").toString().trimmed();
		if(groupName.isEmpty())
		{
			logGlobal->warn("HD resource tree: skipped a group without a name");
			continue;
		}
		if(isReservedResourceTreeName(groupName))
			continue;

		ResourceTreeGroup group;
		group.name = groupName;
		group.marked = groupObject.value("marked").toBool(false);
		loadAlgorithm(groupObject, group.algorithm, group.skipGeneration);
		if(groupObject.value(QStringLiteral("processing")).isObject())
		{
			HighResGeneration::ResourceProcessingConfig parsedProcessing;
			if(parseProcessingObject(
				groupObject.value(QStringLiteral("processing")).toObject(),
				parsedProcessing
			))
			{
				group.processing = std::move(parsedProcessing);
			}
		}
		loadFiles(groupObject.value("files").toArray(), group.files, groupName);
		for(const QJsonValue & folderValue : childDirectories(groupObject))
		{
			ResourceTreeFolder folder;
			if(loadNode(folderValue.toObject(), folder, groupName, 1))
				group.folders.push_back(std::move(folder));
		}
		loadedGroups.push_back(std::move(group));
	}

	if(loadedGroups.empty() && loadedRootFiles.empty())
		return false;
	if(!legacyPath.isEmpty())
	{
		QDir().mkpath(QFileInfo(path).absolutePath());
		QFile::copy(legacyPath, path);
	}
	resourceModel->resourceTreeRootFiles = std::move(loadedRootFiles);
	resourceModel->resourceTreeGroups = std::move(loadedGroups);
	loadProcessingProfiles();
	return true;
}



void HighResModDialog::buildFallbackResourceTree()
{
	resourceModel->resourceTreeRootName = tr("Root directory");
	resourceModel->resourceTreeRootFiles.clear();
	resourceModel->resourceTreeGroups.clear();
	for(const QString & groupName : {QStringLiteral("本体"), QStringLiteral("资料片")})
	{
		ResourceTreeGroup group;
		group.name = groupName;
		resourceModel->resourceTreeGroups.push_back(std::move(group));
	}

	for(const auto & categoryResources : resourceModel->resourceCatalog)
	{
		for(const ResourcePath & resource : categoryResources.second)
		{
			const int groupIndex =
				HighResModGenerator::categoryForResource(resource) == HighResModGenerator::EResourceCategory::EXPANSION
				? 1
				: 0;
			const QString categoryKey = HighResModGenerator::categoryKey(
				HighResModGenerator::semanticCategoryForResource(resource)
			);
			ResourceTreeGroup & group = resourceModel->resourceTreeGroups[groupIndex];
			auto folder = std::find_if(
				group.folders.begin(),
				group.folders.end(),
				[](const ResourceTreeFolder & candidate)
				{
					return candidate.name == QStringLiteral("自动分类");
				}
			);
			if(folder == group.folders.end())
			{
				ResourceTreeFolder created;
				created.name = QStringLiteral("自动分类");
				group.folders.push_back(std::move(created));
				folder = std::prev(group.folders.end());
			}
			const QString categoryName = categoryKey.isEmpty() ? QStringLiteral("未映射资源") : categoryKey;
			auto category = std::find_if(
				folder->children.begin(),
				folder->children.end(),
				[&categoryName](const ResourceTreeFolder & candidate)
				{
					return candidate.name == categoryName;
				}
			);
			if(category == folder->children.end())
			{
				ResourceTreeFolder created;
				created.name = categoryName;
				if(HighResModGenerator::semanticCategoryForResource(resource)
					== HighResModGenerator::EResourceCategory::TERRAIN_TILES)
				{
					created.algorithm = HighResModGenerator::EAlgorithm::TERRAIN_SEAM_HD;
				}
				folder->children.push_back(std::move(created));
				category = std::prev(folder->children.end());
			}
			category->files.push_back(resource);
		}
	}
}

HighResModDialog::DefAnimationAutoDetectResult
HighResModDialog::autoDetectDefAnimations(
	bool applyChanges,
	bool storeDefaultOverrides
)
{
	DefAnimationAutoDetectResult result;
	const ISimpleResourceLoader * loader = CResourceHandler::get();
	if(loader == nullptr)
		return result;

	std::vector<ResourcePath> defResources;
	QSet<QString> seenKeys;
	for(const auto & [category, resources] : resourceModel->resourceCatalog)
	{
		(void)category;
		for(const ResourcePath & resource : resources)
		{
			if(resource.getType() != EResType::ANIMATION)
				continue;
			const QString key = resourceCacheKey(resource);
			if(seenKeys.contains(key))
				continue;
			seenKeys.insert(key);
			defResources.push_back(resource);
		}
	}
	std::sort(
		defResources.begin(),
		defResources.end(),
		[](const ResourcePath & lhs, const ResourcePath & rhs)
		{
			return resourceNameLess(lhs.getOriginalName(), rhs.getOriginalName());
		}
	);
	result.totalDefCount = static_cast<int>(defResources.size());

	struct BatchItem
	{
		ResourcePath resource;
		std::vector<unsigned char> bytes;
		HighResMvp::DefAnimationClassification classification;
		std::string error;
	};

	constexpr size_t batchSize = 64;
	const size_t hardwareThreads = std::max<size_t>(
		1,
		std::min<size_t>(std::thread::hardware_concurrency(), 8)
	);

	for(size_t offset = 0; offset < defResources.size(); offset += batchSize)
	{
		const size_t end = std::min(offset + batchSize, defResources.size());
		std::vector<BatchItem> batch;
		batch.reserve(end - offset);
		for(size_t index = offset; index < end; ++index)
		{
			const ResourcePath & resource = defResources[index];
			const auto resourceStream = loader->load(resource);
			if(!resourceStream)
			{
				++result.skippedCount;
				continue;
			}
			const auto rawData = resourceStream->readAll();
			if(rawData.second <= 0 || rawData.second > std::numeric_limits<int>::max())
			{
				++result.skippedCount;
				continue;
			}
			BatchItem item;
			item.resource = resource;
			item.bytes.assign(
				rawData.first.get(),
				rawData.first.get() + rawData.second
			);
			batch.push_back(std::move(item));
		}

		const size_t workerCount = std::min(hardwareThreads, batch.size());
		if(workerCount <= 1)
		{
			for(BatchItem & item : batch)
			{
				item.classification = HighResMvp::classifyDefAnimationFromMemory(
					item.bytes,
					item.error
				);
			}
		}
		else
		{
			std::atomic<size_t> nextIndex{0};
			std::vector<std::thread> workers;
			workers.reserve(workerCount);
			for(size_t worker = 0; worker < workerCount; ++worker)
			{
				workers.emplace_back([&batch, &nextIndex]()
				{
					while(true)
					{
						const size_t itemIndex = nextIndex.fetch_add(1);
						if(itemIndex >= batch.size())
							break;
						BatchItem & item = batch[itemIndex];
						item.classification = HighResMvp::classifyDefAnimationFromMemory(
							item.bytes,
							item.error
						);
					}
				});
			}
			for(std::thread & worker : workers)
				worker.join();
		}

		for(const BatchItem & item : batch)
		{
			if(item.classification.kind == HighResMvp::DefAnimationKind::INVALID)
			{
				++result.skippedCount;
				logGlobal->debug(
					"HD resource tree: failed to classify DEF %s: %s",
					item.resource.getName().c_str(),
					item.error.c_str()
				);
				continue;
			}

			++result.classifiedCount;
			const bool previousAnimation =
				resourceModel->animationForResource(item.resource);
			const bool detectedAnimation = item.classification.animation;
			if(applyChanges)
			{
				if(storeDefaultOverrides)
				{
					resourceModel->resourceAnimationOverrides.insert_or_assign(
						item.resource,
						detectedAnimation
					);
				}
				else if(detectedAnimation != previousAnimation)
				{
					if(detectedAnimation == (item.resource.getType() == EResType::ANIMATION))
						resourceModel->resourceAnimationOverrides.erase(item.resource);
					else
						resourceModel->resourceAnimationOverrides.insert_or_assign(
							item.resource,
							detectedAnimation
						);
				}
			}

			if(detectedAnimation != previousAnimation)
			{
				DefAnimationAutoDetectChange change;
				change.resource = item.resource;
				change.previousAnimation = previousAnimation;
				change.animation = detectedAnimation;
				change.kind = QString::fromLatin1(
					HighResMvp::defAnimationKindName(item.classification.kind)
				);
				change.frameCount = static_cast<int>(item.classification.frameCount);
				change.groupCount = static_cast<int>(item.classification.groupCount);
				change.reason = QString::fromStdString(item.classification.reason);
				result.changes.push_back(std::move(change));
			}
		}
	}

	logGlobal->info(
		"HD resource tree: automatically classified %d/%d DEF resources (%d changed, %d skipped)",
		result.classifiedCount,
		result.totalDefCount,
		static_cast<int>(result.changes.size()),
		result.skippedCount
	);
	return result;
}

void HighResModDialog::classifyFallbackDefAnimations()
{
	autoDetectDefAnimations(true, true);
}



void HighResModDialog::regroupMainMenuResources()
{
	const auto catalog = resourceModel->resourceCatalog.find(HighResModGenerator::EResourceCategory::MAIN_MENU);
	if(catalog == resourceModel->resourceCatalog.end() || catalog->second.empty())
		return;

	const QString interfaceName = QStringLiteral("界面");
	const QString mainMenuName = QStringLiteral("主页菜单");
	QSet<QString> menuKeys;
	for(const ResourcePath & resource : catalog->second)
		menuKeys.insert(resourceCacheKey(resource));

	std::function<void(std::vector<ResourceTreeFolder> &)> removeMenuFiles;
	removeMenuFiles = [this, &menuKeys, &mainMenuName, &removeMenuFiles](std::vector<ResourceTreeFolder> & folders)
	{
		for(size_t folderIndex = 0; folderIndex < folders.size();)
		{
			ResourceTreeFolder & folder = folders[folderIndex];
			const bool isMainMenuFolder = folder.name == mainMenuName;
			const bool containsMenuResource = std::any_of(
				folder.files.begin(),
				folder.files.end(),
				[this, &menuKeys](const ResourcePath & resource)
				{
					return menuKeys.contains(resourceCacheKey(resource));
				}
			);
			std::erase_if(folder.files, [this, &menuKeys](const ResourcePath & resource)
			{
				return menuKeys.contains(resourceCacheKey(resource));
			});
			removeMenuFiles(folder.children);
			if(containsMenuResource && folder.files.empty() && folder.children.empty() && !isMainMenuFolder)
			{
				folders.erase(folders.begin() + folderIndex);
				continue;
			}
			++folderIndex;
		}
	};
	for(ResourceTreeGroup & group : resourceModel->resourceTreeGroups)
		removeMenuFiles(group.folders);

	if(resourceModel->resourceTreeGroups.empty())
	{
		ResourceTreeGroup group;
		group.name = QStringLiteral("本体");
		resourceModel->resourceTreeGroups.push_back(std::move(group));
	}

	auto group = std::find_if(
		resourceModel->resourceTreeGroups.begin(),
		resourceModel->resourceTreeGroups.end(),
		[](const ResourceTreeGroup & candidate)
		{
			return candidate.name == QStringLiteral("本体");
		}
	);
	if(group == resourceModel->resourceTreeGroups.end())
		group = resourceModel->resourceTreeGroups.begin();

	ResourceTreeFolder * interfaceFolder = nullptr;
	for(ResourceTreeFolder & folder : group->folders)
	{
		if(folder.name == interfaceName)
		{
			interfaceFolder = &folder;
			break;
		}
	}
	if(!interfaceFolder)
	{
		ResourceTreeFolder created;
		created.name = interfaceName;
		group->folders.insert(group->folders.begin(), std::move(created));
		interfaceFolder = &group->folders.front();
	}

	ResourceTreeFolder menuFolder;
	menuFolder.name = mainMenuName;
	menuFolder.algorithm = HighResModGenerator::EAlgorithm::REALESRGAN;
	QSet<QString> menuFileKeys;
	for(size_t index = interfaceFolder->children.size(); index > 0; --index)
	{
		ResourceTreeFolder & child = interfaceFolder->children[index - 1];
		if(child.name != mainMenuName)
			continue;
		for(const ResourcePath & resource : child.files)
		{
			const QString key = resourceCacheKey(resource);
			if(menuFileKeys.contains(key))
				continue;
			menuFileKeys.insert(key);
			menuFolder.files.push_back(resource);
		}
		interfaceFolder->children.erase(interfaceFolder->children.begin() + (index - 1));
	}
	for(const ResourcePath & resource : catalog->second)
	{
		const QString key = resourceCacheKey(resource);
		if(menuFileKeys.contains(key))
			continue;
		menuFileKeys.insert(key);
		menuFolder.files.push_back(resource);
	}
	std::sort(
		menuFolder.files.begin(),
		menuFolder.files.end(),
		[](const ResourcePath & lhs, const ResourcePath & rhs)
		{
			return resourceNameLess(lhs.getOriginalName(), rhs.getOriginalName());
		}
	);
	interfaceFolder->children.insert(interfaceFolder->children.begin(), std::move(menuFolder));
}



void HighResModDialog::refreshUnmappedResources()
{
	std::erase_if(
		resourceModel->resourceTreeGroups,
		[this](const ResourceTreeGroup & group)
		{
			return group.virtualGroup
				|| isReservedResourceTreeName(group.name);
		}
	);

	const auto configDefaultAlgorithm = [this]()
	{
		std::map<HighResModGenerator::EAlgorithm, size_t> counts;
		std::function<void(const ResourceTreeFolder &, bool)> countFolder;
		countFolder = [&counts, &countFolder](
			const ResourceTreeFolder & folder,
			bool inheritedSkip
		)
		{
			const bool skip = inheritedSkip || folder.skipGeneration;
			if(!skip && !folder.files.empty())
				counts[folder.algorithm] += folder.files.size();
			for(const ResourceTreeFolder & child : folder.children)
				countFolder(child, skip);
		};
		for(const ResourceTreeGroup & group : resourceModel->resourceTreeGroups)
		{
			if(!group.skipGeneration && !group.files.empty())
				counts[group.algorithm] += group.files.size();
			for(const ResourceTreeFolder & folder : group.folders)
				countFolder(folder, group.skipGeneration);
		}

		HighResModGenerator::EAlgorithm result =
			HighResModGenerator::EAlgorithm::REALESRGAN;
		size_t resultCount = 0;
		for(const auto & [algorithm, count] : counts)
		{
			if(count > resultCount)
			{
				result = algorithm;
				resultCount = count;
			}
		}
		return result;
	}();

	QSet<QString> assignedResources;
	for(const ResourcePath & resource : resourceModel->resourceTreeRootFiles)
		assignedResources.insert(resourceCacheKey(resource));

	std::function<void(const ResourceTreeFolder &)> collectFolder;
	collectFolder = [this, &collectFolder, &assignedResources](
		const ResourceTreeFolder & folder
	)
	{
		for(const ResourcePath & resource : folder.files)
			assignedResources.insert(resourceCacheKey(resource));
		for(const ResourceTreeFolder & child : folder.children)
			collectFolder(child);
	};
	for(const ResourceTreeGroup & group : resourceModel->resourceTreeGroups)
	{
		for(const ResourcePath & resource : group.files)
			assignedResources.insert(resourceCacheKey(resource));
		for(const ResourceTreeFolder & folder : group.folders)
			collectFolder(folder);
	}

	ResourceTreeGroup physical;
	physical.name = QStringLiteral("文件结构");
	physical.virtualGroup = true;
	physical.algorithm = configDefaultAlgorithm;
	for(const auto & [category, resources] : resourceModel->resourceCatalog)
	{
		Q_UNUSED(category);
		for(const ResourcePath & resource : resources)
		{
			if(assignedResources.contains(resourceCacheKey(resource)))
				continue;

			PhysicalSource source;
			const auto sourceLocation =
				resourceModel->resourceSources.find(resource);
			if(
				sourceLocation != resourceModel->resourceSources.end()
				&& !sourceLocation->second.empty()
			)
			{
				source.path = sourceLocation->second.back().path;
				source.entry = sourceLocation->second.back().entry;
			}
			else if(isDataSourceSelected())
			{
				source = builtinSource(resource);
			}

			const QStringList directories = physicalComponents(
				source,
				selectedSourceDirectoryName(),
				isDataSourceSelected()
			);
			std::vector<ResourceTreeFolder> * siblings = &physical.folders;
			ResourceTreeFolder * target = nullptr;
			for(const QString & directory : directories)
			{
				auto found = std::find_if(
					siblings->begin(),
					siblings->end(),
					[&directory](const ResourceTreeFolder & folder)
					{
						return folder.name.compare(
							directory,
							Qt::CaseInsensitive
						) == 0;
					}
				);
				if(found == siblings->end())
				{
					ResourceTreeFolder folder;
					folder.name = directory;
					folder.algorithm = configDefaultAlgorithm;
					siblings->push_back(std::move(folder));
					found = std::prev(siblings->end());
				}
				target = &*found;
				siblings = &target->children;
			}
			if(target == nullptr)
				physical.files.push_back(resource);
			else
				target->files.push_back(resource);
		}
	}
	std::function<void(ResourceTreeFolder &)> sortFolder;
	sortFolder = [&sortFolder](ResourceTreeFolder & folder)
	{
		std::sort(
			folder.files.begin(),
			folder.files.end(),
			[](const ResourcePath & left, const ResourcePath & right)
			{
				return resourceNameLess(
					left.getOriginalName(),
					right.getOriginalName()
				);
			}
		);
		for(ResourceTreeFolder & child : folder.children)
			sortFolder(child);
		std::sort(
			folder.children.begin(),
			folder.children.end(),
			[](const ResourceTreeFolder & left, const ResourceTreeFolder & right)
			{
				return left.name.compare(right.name, Qt::CaseInsensitive) < 0;
			}
		);
	};
	std::function<void(ResourceTreeFolder &)> assignTerrainDefaults =
		[&assignTerrainDefaults](ResourceTreeFolder & node)
	{
		const bool allTerrainTiles = !node.files.empty()
			&& std::all_of(
				node.files.begin(),
				node.files.end(),
				[](const ResourcePath & resource)
				{
					return HighResModGenerator::semanticCategoryForResource(resource)
						== HighResModGenerator::EResourceCategory::TERRAIN_TILES;
				}
			);
		if(allTerrainTiles)
			node.algorithm = HighResModGenerator::EAlgorithm::TERRAIN_SEAM_HD;
		for(ResourceTreeFolder & child : node.children)
			assignTerrainDefaults(child);
	};
	for(ResourceTreeFolder & folder : physical.folders)
	{
		assignTerrainDefaults(folder);
		sortFolder(folder);
	}
	std::sort(
		physical.files.begin(),
		physical.files.end(),
		[](const ResourcePath & left, const ResourcePath & right)
		{
			return resourceNameLess(
				left.getOriginalName(),
				right.getOriginalName()
			);
		}
	);
	resourceModel->resourceTreeGroups.push_back(std::move(physical));
}

bool HighResModDialog::isReservedResourceTreeName(const QString & name)
{
	return name.trimmed().compare(
		QStringLiteral("文件结构"),
		Qt::CaseInsensitive
	) == 0
		|| name.trimmed().compare(
			QStringLiteral("File structure"),
			Qt::CaseInsensitive
		) == 0
		|| name.trimmed().compare(
			QStringLiteral("物理目录结构"),
			Qt::CaseInsensitive
		) == 0
		|| name.trimmed().compare(
			QStringLiteral("未分类"),
			Qt::CaseInsensitive
		) == 0;
}



bool HighResModDialog::writeResourceTree(QString & error)
{
	const auto saveFiles = [this](const std::vector<ResourcePath> & nodeFiles)
	{
		QJsonArray files;
		for(const ResourcePath & resource : nodeFiles)
		{
			QJsonObject fileObject{
				{"name", QString::fromStdString(resource.getOriginalName()).toUpper()},
				{"type", static_cast<int>(resource.getType())}
			};
			const QString key = resourceCacheKey(resource);
			const QString reference = resourceModel->resourceReferences.value(key).trimmed();
			if(!reference.isEmpty())
				fileObject.insert("reference", reference);
			const auto animation =
				resourceModel->resourceAnimationOverrides.find(resource);
			if(animation != resourceModel->resourceAnimationOverrides.end())
				fileObject.insert("animation", animation->second);
			if(const auto * seedConfig = resourceModel->seedConfigForResource(resource))
			{
				if(seedConfig->seed.has_value())
					fileObject.insert(QStringLiteral("seed"), *seedConfig->seed);
				if(!seedConfig->frameSeeds.empty())
				{
					QJsonObject frameSeedsObject;
					for(const auto & [frameNumber, frameSeed] : seedConfig->frameSeeds)
					{
						if(frameNumber >= 1 && frameSeed >= 0)
							frameSeedsObject.insert(QString::number(frameNumber), frameSeed);
					}
					if(!frameSeedsObject.isEmpty())
						fileObject.insert(QStringLiteral("frameSeeds"), frameSeedsObject);
				}
			}
			if(const auto * refineConfig = resourceModel->refineConfigForResource(resource))
			{
				if(refineConfig->refine.has_value() && !refineConfig->refine->empty())
				{
					fileObject.insert(
						QStringLiteral("refine"),
						serializeRefineObject(*refineConfig->refine)
					);
				}
				if(!refineConfig->frameRefines.empty())
				{
					QJsonObject frameRefinesObject;
					for(const auto & [frameNumber, frameRefine] : refineConfig->frameRefines)
					{
						if(frameNumber >= 1 && !frameRefine.empty())
						{
							frameRefinesObject.insert(
								QString::number(frameNumber),
								serializeRefineObject(frameRefine)
							);
						}
					}
					if(!frameRefinesObject.isEmpty())
						fileObject.insert(QStringLiteral("frameRefines"), frameRefinesObject);
				}
			}
			if(const auto * edgeFeatherConfig = resourceModel->edgeFeatherConfigForResource(resource))
			{
				if(edgeFeatherConfig->edgeFeather.has_value()
					&& !edgeFeatherConfig->edgeFeather->empty())
				{
					fileObject.insert(
						QStringLiteral("edgeFeather"),
						serializeEdgeFeatherObject(*edgeFeatherConfig->edgeFeather)
					);
				}
				if(!edgeFeatherConfig->frameEdgeFeathers.empty())
				{
					QJsonObject frameFeathersObject;
					for(const auto & [frameNumber, frameFeather] : edgeFeatherConfig->frameEdgeFeathers)
					{
						if(frameNumber >= 1 && !frameFeather.empty())
						{
							frameFeathersObject.insert(
								QString::number(frameNumber),
								serializeEdgeFeatherObject(frameFeather)
							);
						}
					}
					if(!frameFeathersObject.isEmpty())
						fileObject.insert(QStringLiteral("frameEdgeFeathers"), frameFeathersObject);
				}
			}
			files.push_back(fileObject);
		}
		return files;
	};

	const auto saveAlgorithm = [](
		QJsonObject & object,
		bool skipGeneration,
		HDAlgorithm algorithm,
		bool hasFiles
	)
	{
		if(skipGeneration)
			object.insert("algorithm", QStringLiteral("none"));
		else if(hasFiles)
			object.insert("algorithm", algorithmTreeKey(algorithm));
	};

	std::function<QJsonObject(const ResourceTreeFolder &)> saveDirectory;
	saveDirectory = [&saveDirectory, &saveFiles, &saveAlgorithm](
		const ResourceTreeFolder & node
	)
	{
		QJsonArray directories;
		for(const ResourceTreeFolder & child : node.children)
			directories.push_back(saveDirectory(child));

		QJsonObject nodeObject{
			{"name", node.name},
			{"dirs", directories},
			{"files", saveFiles(node.files)},
		};
		if(node.marked)
			nodeObject.insert("marked", true);
		saveAlgorithm(
			nodeObject,
			node.skipGeneration,
			node.algorithm,
			!node.files.empty()
		);
		return nodeObject;
	};

	QJsonArray directories;
	for(const ResourceTreeGroup & group : resourceModel->resourceTreeGroups)
	{
		if(group.virtualGroup)
			continue;
		QJsonArray childDirectories;
		for(const ResourceTreeFolder & folder : group.folders)
			childDirectories.push_back(saveDirectory(folder));

		QJsonObject groupObject{
			{"name", group.name},
			{"dirs", childDirectories},
			{"files", saveFiles(group.files)},
		};
		if(group.marked)
			groupObject.insert("marked", true);
		saveAlgorithm(
			groupObject,
			group.skipGeneration,
			group.algorithm,
			!group.files.empty()
		);
		directories.push_back(groupObject);
	}

	const QJsonObject root{
		{"name", resourceModel->resourceTreeRootName},
		{"dirs", directories},
		{"files", saveFiles(resourceModel->resourceTreeRootFiles)},
	};
	const QString path = resourceTreePath();
	QDir().mkpath(QFileInfo(path).absolutePath());
	QSaveFile file(path);
	const QByteArray serialized = QJsonDocument(root).toJson(QJsonDocument::Indented);
	if(!file.open(QIODevice::WriteOnly)
	   || file.write(serialized) != serialized.size()
	   || !file.commit())
	{
		const QString detail = file.errorString();
		error = detail.isEmpty()
			? tr("Could not write %1.").arg(path)
			: tr("Could not write %1: %2").arg(path, detail);
		return false;
	}
	if(!writeAllProcessingProfiles(error))
		return false;
	setStatusText(tr("Resource tree saved to %1").arg(path));
	return true;
}

void HighResModDialog::saveResourceTree()
{
	QString error;
	if(writeResourceTree(error))
		return;
	logGlobal->error("Failed to save resource tree: %s", error.toStdString());
	QMessageBox::critical(
		this,
		tr("Failed to save resource tree"),
		error
	);
}



void HighResModDialog::refreshGenerationExcludedResources()
{
	QSet<QString> excluded;
	std::map<ResourcePath, HighResModGenerator::EAlgorithm> algorithms;
	std::function<void(const ResourceTreeFolder &, bool)> scanNode;
	scanNode = [&scanNode, &excluded, &algorithms](
		const ResourceTreeFolder & node,
		bool inheritedSkip
	)
	{
		const bool skipNode = inheritedSkip || node.skipGeneration;
		for(const ResourcePath & resource : node.files)
		{
			if(skipNode)
				excluded.insert(resourceCacheKey(resource));
			else
				algorithms.try_emplace(resource, node.algorithm);
		}
		for(const ResourceTreeFolder & child : node.children)
			scanNode(child, skipNode);
	};

	for(const ResourcePath & resource : resourceModel->resourceTreeRootFiles)
		algorithms.try_emplace(resource, HDAlgorithm::REALESRGAN);
	for(const ResourceTreeGroup & group : resourceModel->resourceTreeGroups)
	{
		for(const ResourcePath & resource : group.files)
		{
			if(group.skipGeneration)
				excluded.insert(resourceCacheKey(resource));
			else
				algorithms.try_emplace(resource, group.algorithm);
		}
		for(const ResourceTreeFolder & folder : group.folders)
			scanNode(folder, group.skipGeneration);
	}

	const bool algorithmsChanged =
		resourceModel->resourceAlgorithms != algorithms;
	resourceModel->generationExcludedResourceKeys = std::move(excluded);
	resourceModel->resourceAlgorithms = std::move(algorithms);
	if(algorithmsChanged)
		resourceModel->clearGeneratedState();
	for(const QString & key : resourceModel->generationExcludedResourceKeys)
		resourceModel->selectedResourceKeys.remove(key);
}
