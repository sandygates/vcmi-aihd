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
	void handleRequest(
		const QString & mountPoint,
		const QString & path,
		const QByteArray & method,
		const QByteArray & body,
		HighResWebResponse & response
	) override;
	void setTargetResource(
		const ResourcePath & resource,
		const QString & sourcePath,
		const QString & sourceEntry
	);
	void setSourceResource(
		const ResourcePath & resource,
		const QString & sourcePath,
		const QString & sourceEntry
	);
	using ManualCutoutHandler =
		std::function<void(const ResourcePath &, int)>;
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
		QVector<QByteArray> framePngs;
		QVector<QImage> fingerprints;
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
	};

	struct ScanResult
	{
		QVector<PairingItem> leftItems;
		QVector<PairingItem> rightItems;
		QVector<QVector<QPair<int, double>>> leftCandidates;
		QVector<QVector<QPair<int, double>>> rightCandidates;
		QString error;
	};

	struct GuiSelection
	{
		std::optional<ResourcePath> resource;
		QString resourceName;
		QString sourcePath;
		QString sourceEntry;
		QString localPath;
		qint64 fileSize = 0;
		QVector<int> previewFrames;
		QVector<QPair<int, int>> frameReferences;
		QVector<QByteArray> previewPngs;
		QSize sourceSize;
		int sourceFrameCount = 0;
		bool animation = false;
		bool loaded = false;
	};

	void handleEditorRequest(
		httplib::Response & response,
		const QByteArray & method,
		const QString & path,
		const QByteArray & body
	);
	void startScan(httplib::Response & response, const QByteArray & body);
	void openManualCutout(httplib::Response & response, const QByteArray & body);
	void autoMap(httplib::Response & response);
	bool beginScan(
		const QString & leftDirectory,
		const QString & rightDirectory,
		QString & error
	);
	void startGuiDirectoryScan();
	void finishScan(ScanResult result);
	void savePairs(httplib::Response & response, const QByteArray & body);
	void sendConfig(httplib::Response & response);
	void saveConfig(httplib::Response & response, const QByteArray & body);
	void sendPairingData(httplib::Response & response);
	void sendGuiSelection(httplib::Response & response);
	void sendStatus(httplib::Response & response);
	void sendPreview(
		httplib::Response & response,
		const QString & side,
		int id,
		int previewFrame
	);
	void sendGuiPreview(
		httplib::Response & response,
		const QString & side,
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
	void sendJson(httplib::Response & response, int status, const QJsonObject & payload);
	void sendBytes(
		httplib::Response & response,
		int status,
		const QByteArray & data,
		const QByteArray & contentType
	);
	void sendNotFound(httplib::Response & response);
	QByteArray resourceData(const QString & path) const;
	QString pairingsPath() const;
	QString mappingsPath() const;
	QJsonObject pairingsDocument() const;
	QJsonObject mappingsDocument() const;
	QJsonObject buildData() const;
	QJsonObject guiSelectionJson() const;
	QString referenceForItem(const PairingItem & item, int frameIndex) const;
	QString maskPathForItem(const PairingItem & item, int frameIndex) const;
	bool itemHasCutout(const PairingItem & item, int frameIndex) const;
	QString guiSelectionFileName(const GuiSelection & selection) const;
	void ensureGuiSelectionItems();
	void restoreSourceForTarget();
	bool applySavedPairings();
	bool applyMappingsDocument(const QJsonObject & document);
	bool applyLegacyPairingsDocument(const QJsonObject & document);
	void saveMappingsFile(QString & error) const;
	void saveLegacyPairingsFile(QString & error) const;
	void applyGuiPairing();
	void fillUnpairedAutomatically();
	bool ensureGuiSelectionPreview(GuiSelection & selection, QString & error);
	bool ensureItemFrames(PairingItem & item, QString & error);
	GuiSelection * guiSelectionForSide(const QString & side);
	const PairingItem * itemForSide(const QString & side, int id) const;
	PairingItem * mutableItemForSide(const QString & side, int id);
	int frameIndexForReference(
		const PairingItem & item,
		int group,
		int frame
	) const;

	mutable QMutex requestMutex;
	ManualCutoutHandler manualCutoutHandler;
	QString leftDirectory;
	QString rightDirectory;
	QString scanError;
	int guiSelectionRevision = 0;
	bool guiPairingPending = false;
	GuiSelection guiTarget;
	GuiSelection guiSource;
	QVector<PairingItem> leftItems;
	QVector<PairingItem> rightItems;
	QVector<QVector<QPair<int, double>>> leftCandidates;
	QVector<QVector<QPair<int, double>>> rightCandidates;
	QVector<Pairing> pairs;
	QHash<QString, QString> maskPaths;
	std::thread scanThread;
	std::atomic<int> scanProgress {0};
	bool scanning = false;
};
