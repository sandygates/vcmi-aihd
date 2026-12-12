/*
 * HighResContourEditorModule.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include "HighResWebModule.h"

#include <QString>

class HighResContourEditorModule final : public HighResWebModule
{
public:
	explicit HighResContourEditorModule(QString buildRoot = {});

	QVector<QString> mountPoints() const override;
	void handleRequest(
		const QString & mountPoint,
		const QString & path,
		const QByteArray & method,
		const QByteArray & body,
		HighResWebResponse & response
	) override;

private:
	struct MappingPairContext
	{
		QString mappingPath;
		QString mappingDirectory;
		QString targetReference;
		QString sourceReference;
		QString maskPath;
		QString contourPath;
		int targetGroup = -1;
		int targetFrame = -1;
		int sourceFrame = -1;
	};

	QByteArray editorPage();
	QJsonObject mappingList() const;
	MappingPairContext mappingPairContext(
		const QString & pairKey,
		QString & error
	) const;
	void getMappingPairMask(
		const QString & pairKey,
		int frame,
		HighResWebResponse & response
	) const;
	void getMappingPairContour(
		const QString & pairKey,
		int frame,
		HighResWebResponse & response
	) const;
	void saveMappingPair(
		const QString & pairKey,
		int frame,
		const QByteArray & body,
		HighResWebResponse & response
	);
	QByteArray readFile(const QString & path) const;
	QJsonObject readJsonObject(
		const QString & path,
		const QJsonObject & fallback
	) const;
	bool writeJsonObject(
		const QString & path,
		const QJsonObject & object,
		QString & error
	) const;
	void getManualContour(
		int frame,
		HighResWebResponse & response
	) const;
	void getManualMask(
		int frame,
		HighResWebResponse & response
	) const;
	void saveManualContour(
		int frame,
		const QByteArray & body,
		HighResWebResponse & response
	);
	void saveManualMask(
		int frame,
		const QByteArray & body,
		HighResWebResponse & response
	);
	void saveSelection(
		const QByteArray & body,
		HighResWebResponse & response
	);

	QString buildRoot;
	QByteArray cachedEditorPage;
};
