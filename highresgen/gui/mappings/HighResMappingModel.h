/*
 * HighResMappingModel.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "../../realesrgan_mvp/src/Manifest.h"
#include "../../../lib/filesystem/ResourcePath.h"

#include <QSet>
#include <QString>

#include <optional>
#include <string>
#include <vector>

namespace HighResUi
{
struct HighResMappingSource
{
	ResourcePath resource;
	HighResMvp::ManifestInputType type = HighResMvp::ManifestInputType::ANIMATION;
	std::string role = "base";
	std::optional<size_t> groupIndex;
	std::optional<size_t> frameIndex;
	QString path;
	QString entry;
};

struct HighResMappingDefinition
{
	QString id;
	QString groupId;
	ResourcePath target;
	std::vector<HighResMappingSource> sources;
	HighResMvp::ManifestMapping mapping;
	bool modified = false;
};

struct HighResMappingGroup
{
	QString id;
	QString category;
	QString title;
	QString target;
	QString source;
	QString status;
	bool selectable = true;
	bool selected = false;
	bool required = false;
	size_t ruleCount = 0;
	std::vector<HighResMappingDefinition> mappings;
};

class HighResMappingModel
{
public:
	bool load(
		const QString & sourceId,
		const QString & configName,
		QString & error
	);

	const std::vector<HighResMappingGroup> & groups() const;
	HighResMappingGroup * findGroup(const QString & id);
	const HighResMappingGroup * findGroup(const QString & id) const;
	HighResMappingDefinition * findMapping(const QString & groupId, size_t index);
	void setGroup(const HighResMappingGroup & group);
	bool removeMapping(const QString & groupId, size_t index);
	void loadUserMappings();
	bool saveUserMappings(QString & error) const;
	QSet<QString> selectedGroupIds() const;
	void setSelectedGroupIds(const QSet<QString> & selected);
	void setGroupSelected(const QString & groupId, bool selected);
	void saveSelection() const;

	/// Returns checked mappings whose target is present in the resource selection.
	std::vector<HighResMappingDefinition> selectedMappingsForResources(
		const std::vector<ResourcePath> & resources
	) const;
	size_t selectedRuleCountForResources(
		const std::vector<ResourcePath> & resources
	) const;
	size_t selectedGroupCount() const;
	size_t selectedGroupCountForResources(
		const std::vector<ResourcePath> & resources
	) const;

private:
	bool loadSpecialtyMappings(QString & error);
	bool loadCutoutBoundaries(QString & error);
	bool loadMoraleMappings(QString & error);
	bool loadSkillMappings(QString & error);
	bool loadHeroInfoMapping(QString & error);
	bool loadSpellIntMapping(QString & error);
	bool loadCreatureSmallMappings(QString & error);
	bool loadMainMenuMappings(QString & error);
	bool loadConfiguredMappings(QString & error);
	void loadSelection();

	std::vector<HighResMappingGroup> mappingGroups;
	QString configuredSourceId = QStringLiteral("data");
	QString configuredConfigName = QStringLiteral("Real-ESRGAN");
};
}
