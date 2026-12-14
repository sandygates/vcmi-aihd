/*
 * HighResModCatalog.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include <QString>

#include <map>
#include <memory>
#include <string>
#include <vector>

class JsonNode;

class HighResModCatalog
{
public:
	HighResModCatalog();

	std::vector<std::string> allMods() const;
	bool contains(const std::string & modId) const;
	QString name(const std::string & modId) const;
	QString directory(const std::string & modId) const;
	const JsonNode & filesystemConfig(const std::string & modId) const;

private:
	struct Entry
	{
		QString name;
		QString directory;
		std::shared_ptr<JsonNode> config;
	};

	std::map<std::string, Entry> entries;
};
