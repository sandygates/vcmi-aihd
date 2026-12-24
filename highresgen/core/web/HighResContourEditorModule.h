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
#include "../generation/upscale/HighResUpscaleCache.h"

#include <QHash>
#include <QImage>
#include <QString>
#include <QStringList>

#include <memory>
#include <mutex>

class BiRefNetSegmenter;
class HighResUpscaleService;

class HighResContourEditorModule final : public HighResWebModule
{
public:
	explicit HighResContourEditorModule(
		QString buildRoot = {},
		QString modelDirectory = {}
	);
	~HighResContourEditorModule() override;

	QVector<QString> mountPoints() const override;
	bool canHandleRequestDirectly(
		const QString & path,
		const QByteArray & method
	) const override;
	void handleRequest(
		const QString & mountPoint,
		const QString & path,
		const QString & query,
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
		QString legacyContourPath;
		int targetGroup = -1;
		int targetFrame = -1;
		int sourceFrame = -1;
	};

	QByteArray editorPage();
	QJsonObject nativeBundle(QString & error);
	QByteArray originalSourceAtlas(QString & error) const;
	QImage loadMappingSourceFrameCached(
		const QString & physicalPath,
		const QString & entry,
		int group,
		int frame,
		QString & error
	) const;
	HighResUpscale::CacheRequest highResRequest(
		const QString & pairKey,
		int frame,
		QString & error
	) const;
	QStringList mappingPairKeys() const;
	QJsonObject cacheEntryJson(const HighResUpscale::CacheEntry & entry) const;
	QJsonObject mappingList() const;
	QJsonObject highResStatuses() const;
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
	void getHighResStatus(
		const QString & pairKey,
		int frame,
		HighResWebResponse & response
	) const;
	void generateHighRes(
		const QString & pairKey,
		int frame,
		HighResWebResponse & response
	);
	void generateAllHighRes(HighResWebResponse & response);
	void getHighResImage(
		const QString & pairKey,
		int frame,
		HighResWebResponse & response
	) const;
	void getHighResJob(
		const QString & jobId,
		HighResWebResponse & response
	) const;
	QJsonObject autoCutoutSchemes() const;
	void runAutoCutout(
		const QString & pairKey,
		int frame,
		const QByteArray & body,
		HighResWebResponse & response
	);
	void prewarmSam2Interactive(
		const QString & pairKey,
		int frame,
		const QByteArray & body,
		HighResWebResponse & response
	);
	void runSam2Interactive(
		const QString & pairKey,
		int frame,
		const QByteArray & body,
		HighResWebResponse & response
	);
	void getAiEdgeMap(
		const QString & pairKey,
		int frame,
		const QByteArray & body,
		HighResWebResponse & response
	);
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
	bool writeFile(
		const QString & path,
		const QByteArray & data,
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
	QString modelDirectory;
	mutable std::mutex cacheMutex;
	mutable std::mutex jobsMutex;
	mutable std::mutex saveMutex;
	mutable QByteArray cachedOriginalSourceAtlas;
	mutable QHash<QString, QImage> cachedSourceFrames;
	mutable QHash<QString, QByteArray> cachedAiEdgeMaps;
	struct Sam2InteractiveSession;
	QHash<QString, QString> aiBatchJobs;
	std::unique_ptr<HighResUpscaleService> upscaleService;
	std::unique_ptr<BiRefNetSegmenter> biRefNetSegmenter;
	std::unique_ptr<Sam2InteractiveSession> sam2Session;
};
