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

#include <QByteArray>
#include <QHash>
#include <QImage>
#include <QJsonObject>
#include <QObject>
#include <QPair>
#include <QPointer>
#include <QTcpServer>
#include <QUrl>
#include <QVector>

#include <atomic>
#include <thread>

class QTcpSocket;

class DefPairingEditorServer final : public QObject
{
	Q_OBJECT

public:
	explicit DefPairingEditorServer(QObject * parent = nullptr);
	~DefPairingEditorServer() override;

	bool start(QString & error);
	QUrl url() const;
	void completeDirectorySelection(const QString & side, const QString & path);

signals:
	void directorySelectionRequested(
		const QString & side,
		const QString & initialPath
	);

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
		QVector<int> previewFrames;
		QVector<QByteArray> previewPngs;
		QVector<QImage> fingerprints;
	};

	struct Pairing
	{
		int leftId = -1;
		int rightId = -1;
		double score = 0;
		bool locked = false;
	};

	struct ScanResult
	{
		QVector<PairingItem> leftItems;
		QVector<PairingItem> rightItems;
		QVector<QVector<QPair<int, double>>> leftCandidates;
		QVector<QVector<QPair<int, double>>> rightCandidates;
		QString error;
	};

	void acceptConnection();
	void readRequest(QTcpSocket * socket);
	void handleRequest(
		QTcpSocket * socket,
		const QByteArray & method,
		const QString & path,
		const QByteArray & body
	);
	void startScan(QTcpSocket * socket, const QByteArray & body);
	void finishScan(ScanResult result);
	void savePairs(QTcpSocket * socket, const QByteArray & body);
	void selectDirectory(QTcpSocket * socket, const QString & side);
	void sendPairingData(QTcpSocket * socket);
	void sendStatus(QTcpSocket * socket);
	void sendPreview(
		QTcpSocket * socket,
		const QString & side,
		int id,
		int previewFrame
	);
	void sendJson(QTcpSocket * socket, int status, const QJsonObject & payload);
	void sendBytes(
		QTcpSocket * socket,
		int status,
		const QByteArray & data,
		const QByteArray & contentType
	);
	void sendNotFound(QTcpSocket * socket);
	QByteArray resourceData(const QString & path) const;
	QString pairingsPath() const;
	QJsonObject pairingsDocument() const;
	QJsonObject buildData() const;
	void applySavedPairings();
	void fillUnpairedAutomatically();
	const PairingItem * itemForSide(const QString & side, int id) const;
	Pairing * pairForLeft(int leftId);
	const Pairing * pairForLeft(int leftId) const;
	bool localPathFromRequest(const QString & requestPath, QString & path) const;

	QTcpServer server;
	QHash<QTcpSocket *, QByteArray> pendingRequests;
	QHash<QString, QPointer<QTcpSocket>> directoryWaiters;
	QString accessToken;
	QString leftDirectory;
	QString rightDirectory;
	QString scanError;
	QVector<PairingItem> leftItems;
	QVector<PairingItem> rightItems;
	QVector<QVector<QPair<int, double>>> leftCandidates;
	QVector<QVector<QPair<int, double>>> rightCandidates;
	QVector<Pairing> pairs;
	std::thread scanThread;
	std::atomic<int> scanProgress {0};
	bool scanning = false;
};
