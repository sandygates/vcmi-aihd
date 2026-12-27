/*
 * DefPairingEditorServer.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include "../../../../lib/filesystem/ResourcePath.h"
#include "../../web/HighResWebModule.h"

#include <QByteArray>
#include <QHash>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QMutex>
#include <QObject>
#include <QPair>
#include <QVector>

#include <atomic>
#include <functional>
#include <optional>
#include <thread>

namespace httplib
{
class Response;
}

class DefPairingEditorServer final : public QObject, public HighResWebModule
{
	Q_OBJECT

public:
	explicit DefPairingEditorServer(QObject * parent = nullptr);
	~DefPairingEditorServer() override;

	QVector<QString> mountPoints() const override;
	bool canHandleRequestDirectly(
		const QString & path,
		const QByteArray & method
	) const override;
	bool isImportantRequest(
		const QString & mountPoint,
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
	void setResourcePickerTree(
		const QJsonArray & groups,
		const QString & sourceLabel
	);
	void setActiveModId(
		const QString & modId,
		const QString & configName = {}
	);
	using ManualCutoutHandler =
		std::function<QString(
			const ResourcePath &,
			const QString &,
			const QString &,
			int
		)>;
	void setManualCutoutHandler(ManualCutoutHandler handler);

private:
	struct PairingItem
	{
		int id = -1;
		QString fileName;
		QString extension;
		qint64 fileSize = 0;
		QSize sourceSize;
		int sourceFrameCount = 1;
		bool animation = false;
		std::optional<ResourcePath> resource;
		QString localPath;
		QString sourcePath;
		QString sourceEntry;
		QVector<int> previewFrames;
		QVector<QPair<int, int>> frameReferences;
		QVector<QByteArray> previewPngs;
		QVector<QByteArray> thumbnailPngs;
		QVector<QByteArray> framePngs;
		QVector<QImage> fingerprints;
		QVector<QByteArray> frameHashes;
	};

	struct Pairing
	{
		int leftId = -1;
		int leftFrame = -1;
		int rightId = -1;
		int rightFrame = -1;
		double score = 0;
		bool locked = false;
		QString cutoutMode = QStringLiteral("none");
		QJsonObject process;
	};

	struct AnimationPairing
	{
		int leftId = -1;
		int rightId = -1;
		double score = 0;
		QJsonObject process;
	};

	struct ExternalMappingEntry
	{
		QString mappingName;
		QString source;
		QString sourceName;
	};

	struct ScanResult
	{
		QVector<PairingItem> leftItems;
		QVector<PairingItem> rightItems;
		QVector<QVector<QPair<int, double>>> leftCandidates;
		QVector<QVector<QPair<int, double>>> rightCandidates;
		QString error;
	};

	struct ResourcePickerNode
	{
		QString id;
		QString name;
		QVector<ResourcePath> files;
		QVector<ResourcePickerNode> children;
	};

	void handleEditorRequest(
		httplib::Response & response,
		const QByteArray & method,
		const QString & path,
		const QByteArray & body
	);
	void handleImageRequest(
		httplib::Response & response,
		const QByteArray & method,
		const QString & path,
		const QString & query
	);
	void startScan(httplib::Response & response, const QByteArray & body);
	bool activateMapping(
		const QString & requestedName,
		QString & error,
		int & errorStatus
	);
	void selectMapping(
		httplib::Response & response,
		const QByteArray & body
	);
	void sendMappings(httplib::Response & response);
	void createMapping(
		httplib::Response & response,
		const QByteArray & body
	);
	void deleteMapping(
		httplib::Response & response,
		const QByteArray & body
	);
	void openManualCutout(httplib::Response & response, const QByteArray & body);
	void autoMap(httplib::Response & response);
	bool beginScan(
		const QString & leftDirectory,
		const QString & rightDirectory,
		QString & error
	);
	void finishScan(ScanResult result);
	void savePairs(httplib::Response & response, const QByteArray & body);
	void sendConfig(httplib::Response & response);
	void saveConfig(httplib::Response & response, const QByteArray & body);
	void sendPairingData(httplib::Response & response);
	void sendStatus(httplib::Response & response);
	void sendResourcePickerTree(httplib::Response & response);
	void sendResourcePickerFiles(
		httplib::Response & response,
		const QByteArray & body
	);
	void sendResourcePickerDetail(
		httplib::Response & response,
		const QString & id
	);
	void addResources(httplib::Response & response, const QByteArray & body);
	void sendThumbnail(
		httplib::Response & response,
		const QString & side,
		int id,
		int frame
	);
	void sendThumbnailAtlas(
		httplib::Response & response,
		const QString & side,
		int id
	);
	void sendPreview(
		httplib::Response & response,
		const QString & side,
		int id,
		int previewFrame
	);
	void sendFrame(
		httplib::Response & response,
		const QString & side,
		int id,
		int frame
	);
	void sendCutoutPreview(
		httplib::Response & response,
		const QString & side,
		int id,
		int frame,
		bool showEdges
	);
	void sendFlagPortPreview(
		httplib::Response & response,
		const QByteArray & body
	);
	void sendH3ShadowPreview(
		httplib::Response & response,
		const QByteArray & body
	);
	void sendCleanBackgroundPreview(
		httplib::Response & response,
		const QByteArray & body
	);
	void sendJson(httplib::Response & response, int status, const QJsonObject & payload);
	void sendBytes(
		httplib::Response & response,
		int status,
		const QByteArray & data,
		const QByteArray & contentType
	);
	void sendNotFound(httplib::Response & response);
	QByteArray resourceData(const QString & path) const;
	QString configRootPath() const;
	QString modConfigRootPath() const;
	void migrateLegacyConfig() const;
	QString pairingsPath() const;
	QString mappingsPath() const;
	QString mappingsRootPath() const;
	QString validatedMappingName(const QString & name) const;
	QString mappingPathForName(const QString & name) const;
	QString effectiveActiveMappingName() const;
	QString externalMappingsStamp(const QString & excludeMappingName) const;
	QHash<QString, QVector<ExternalMappingEntry>> collectExternalTargetMappings(
		const QString & excludeMappingName
	) const;
	QJsonArray buildExternalPairsArray(const QString & excludeMappingName) const;
	QJsonObject pairingsDocument() const;
	QJsonObject mappingsDocument() const;
	QJsonObject buildData(bool includeFrameHashes = true) const;
	QJsonObject resourcePickerFileJson(const ResourcePath & resource) const;
	QJsonObject resourcePickerDetailJson(
		const ResourcePath & resource
	) const;
	void invalidatePairingData();
	QString referenceForItem(const PairingItem & item, int frameIndex) const;
	QString maskPathForItem(const PairingItem & item, int frameIndex) const;
	QString maskPathForImageResource(
		const QString & modId,
		const QString & configName,
		const QString & physicalPath,
		const QString & entry,
		int group,
		int frame
	) const;
	bool itemHasCutout(const PairingItem & item, int frameIndex) const;
	void setActiveModIdLocked(
		const QString & modId,
		const QString & configName = {}
	);
	void ensureResourcePicker();
	bool applySavedPairings();
	bool applyMappingsDocument(const QJsonObject & document);
	bool applyLegacyPairingsDocument(const QJsonObject & document);
	void saveMappingsFile(QString & error) const;
	void fillUnpairedAutomatically();
	void fillAnimationPairsAutomatically();
	QString animationReferenceForItem(const PairingItem & item) const;
	bool ensureItemFrames(
		PairingItem & item,
		QString & error,
		bool includeFullFrames = true
	);
	bool resourcePickerItem(
		const ResourcePath & resource,
		PairingItem & item,
		QString & error
	) const;
	const PairingItem * itemForSide(const QString & side, int id) const;
	PairingItem * mutableItemForSide(const QString & side, int id);
	static bool isSamePairingItem(
		const PairingItem & left,
		const PairingItem & right
	);
	int frameIndexForReference(
		const PairingItem & item,
		int group,
		int frame
	) const;

	mutable QMutex requestMutex;
	mutable QMutex resourcePickerSyncMutex;
	bool pendingResourcePickerUpdate = false;
	QJsonArray pendingResourcePickerTree;
	QString pendingResourcePickerLabel;
	ManualCutoutHandler manualCutoutHandler;
	QString leftDirectory;
	QString rightDirectory;
	QString activeModId;
	QString activeConfigName;
	QString activeMappingName;
	QString scanError;
	QVector<PairingItem> leftItems;
	QVector<PairingItem> rightItems;
	QVector<QVector<QPair<int, double>>> leftCandidates;
	QVector<QVector<QPair<int, double>>> rightCandidates;
	QVector<Pairing> pairs;
	QVector<AnimationPairing> animationPairs;
	QJsonObject documentProcess;
	QHash<QString, QString> maskPaths;
	QVector<ResourcePickerNode> resourcePickerGroups;
	QHash<QString, QVector<ResourcePath>> resourcePickerFilesByNode;
	QHash<QString, ResourcePath> resourcePickerResources;
	QHash<QString, QJsonObject> resourcePickerDetailCache;
	QHash<QString, PairingItem> decodedItemCache;
	QVector<ResourcePath> resourcePickerAllResources;
	QJsonArray resourcePickerSourceTree;
	QString resourcePickerSourceLabel;
	QString resourcePickerError;
	mutable QJsonObject pairingDataCache;
	mutable bool pairingDataCacheValid = false;
	mutable QJsonObject pairingDataCacheLite;
	mutable bool pairingDataCacheLiteValid = false;
	mutable QString pairingDataExternalStamp;
	qint64 activeMappingFileMtimeMs = 0;
	qint64 activeMappingFileSize = -1;
	int pairingDataRevision = 0;
	std::thread scanThread;
	std::atomic<int> scanProgress {0};
	bool scanning = false;
	bool resourcePickerReady = false;
};
