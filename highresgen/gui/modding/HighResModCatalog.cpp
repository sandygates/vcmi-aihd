/*
 * HighResModCatalog.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#include "StdInc.h"

#include "HighResModCatalog.h"

#include "../../../lib/filesystem/Filesystem.h"
#include "../../../lib/json/JsonNode.h"
#include "../../../lib/logging/CLogger.h"
#include "../../../lib/texts/Languages.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>

#include <set>

namespace
{
std::string modIdFromRelativePath(const QString & relativePath)
{
	QStringList segments = QFileInfo(relativePath).dir().path().split(
		QLatin1Char('/'),
		Qt::SkipEmptyParts
	);
	segments.erase(
		std::remove_if(
			segments.begin(),
			segments.end(),
			[](const QString & segment)
			{
				return segment.compare(QStringLiteral("Mods"), Qt::CaseInsensitive) == 0;
			}
		),
		segments.end()
	);

	QStringList idParts;
	for(const QString & segment : segments)
		idParts.push_back(segment.toLower());
	return idParts.join(QLatin1Char('.')).toStdString();
}

QString localizedName(const JsonNode & config, const std::string & modId)
{
	const JsonNode & localized = config[Languages::getPreferredLanguage()]["name"];
	if(localized.isString() && !localized.String().empty())
		return QString::fromStdString(localized.String());
	const JsonNode & fallback = config["name"];
	if(fallback.isString() && !fallback.String().empty())
		return QString::fromStdString(fallback.String());
	return QString::fromStdString(modId);
}

bool isGeneratedDirectory(const QString & directory)
{
	return directory.compare(QStringLiteral("ai-hd"), Qt::CaseInsensitive) == 0
		|| directory.compare(QStringLiteral("hd-edition"), Qt::CaseInsensitive) == 0
		|| directory.endsWith(QStringLiteral("-aihd"), Qt::CaseInsensitive)
		|| directory.startsWith(QStringLiteral("AIHD-"), Qt::CaseInsensitive)
		|| directory.contains(QStringLiteral("-AIHD-"), Qt::CaseInsensitive)
		|| directory.startsWith(QStringLiteral("aihd+"), Qt::CaseInsensitive)
		|| directory.contains(QStringLiteral("-aihd+"), Qt::CaseInsensitive);
}
}

HighResModCatalog::HighResModCatalog()
{
	const auto * filesystem = CResourceHandler::get("initial");
	if(filesystem == nullptr)
		return;
	const auto modsPath = filesystem->getResourceName(
		ResourcePath("MODS", EResType::DIRECTORY)
	);
	if(!modsPath)
	{
		logGlobal->warn("High-res generator: Mods directory was not found");
		return;
	}

	const QString rootPath = pathToQString(*modsPath);
	QDir root(rootPath);
	QDirIterator iterator(
		rootPath,
		{QStringLiteral("mod.json")},
		QDir::Files,
		QDirIterator::Subdirectories
	);
	while(iterator.hasNext())
	{
		const QString path = iterator.next();
		const QStringList segments = root.relativeFilePath(path).split(
			QLatin1Char('/'),
			Qt::SkipEmptyParts
		);
		if(segments.isEmpty() || isGeneratedDirectory(segments.front()))
			continue;

		QFile file(path);
		if(!file.open(QIODevice::ReadOnly))
		{
			logGlobal->warn(
				"High-res generator: failed to read mod metadata %s",
				path.toStdString()
			);
			continue;
		}

		try
		{
			QByteArray data = file.readAll();
			JsonNode config(
				reinterpret_cast<std::byte *>(data.data()),
				static_cast<size_t>(data.size()),
				path.toStdString()
			);
			if(config["modType"].isNull())
				continue;

			const std::string modId = modIdFromRelativePath(root.relativeFilePath(path));
			if(modId.empty())
				continue;

			auto configCopy = std::make_shared<JsonNode>(std::move(config));
			entries.emplace(
				modId,
				Entry{
					localizedName(*configCopy, modId),
					segments.front(),
					std::move(configCopy),
				}
			);
		}
		catch(const std::exception & exception)
		{
			logGlobal->warn(
				"High-res generator: invalid mod metadata %s: %s",
				path.toStdString(),
				exception.what()
			);
		}
	}

	std::set<std::string> ids;
	for(const auto & [id, entry] : entries)
	{
		Q_UNUSED(entry);
		ids.insert(id);
	}
	for(auto iterator = entries.begin(); iterator != entries.end();)
	{
		const std::string & id = iterator->first;
		bool valid = true;
		for(size_t separator = id.find('.'); separator != std::string::npos; separator = id.find('.', separator + 1))
		{
			if(!ids.contains(id.substr(0, separator)))
			{
				valid = false;
				break;
			}
		}
		if(valid)
			++iterator;
		else
			iterator = entries.erase(iterator);
	}
	logGlobal->debug(
		"High-res generator: indexed %d installed mod definitions",
		static_cast<int>(entries.size())
	);
}

std::vector<std::string> HighResModCatalog::allMods() const
{
	std::vector<std::string> result;
	result.reserve(entries.size());
	for(const auto & [id, entry] : entries)
	{
		Q_UNUSED(entry);
		result.push_back(id);
	}
	return result;
}

bool HighResModCatalog::contains(const std::string & modId) const
{
	return entries.contains(modId);
}

QString HighResModCatalog::name(const std::string & modId) const
{
	const auto entry = entries.find(modId);
	return entry == entries.end()
		? QString::fromStdString(modId)
		: entry->second.name;
}

QString HighResModCatalog::directory(const std::string & modId) const
{
	const auto entry = entries.find(modId);
	return entry == entries.end() ? QString() : entry->second.directory;
}

const JsonNode & HighResModCatalog::filesystemConfig(const std::string & modId) const
{
	static const JsonNode empty;
	const auto entry = entries.find(modId);
	return entry == entries.end() ? empty : (*entry->second.config)["filesystem"];
}
