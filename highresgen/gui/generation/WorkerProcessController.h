/*
 * WorkerProcessController.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include "../../core/generation/HighResModGenerator.h"

#include <QByteArray>
#include <QObject>
#include <QProcess>

class QJsonObject;
class QTemporaryFile;

/// Runs vcmihighresgen_worker and converts its JSON-lines output into Qt signals.
class WorkerProcessController final : public QObject
{
	Q_OBJECT

public:
	explicit WorkerProcessController(QObject * parent = nullptr);
	~WorkerProcessController() override;

	static QString discoverExecutable();

	QString executablePath() const;
	void setExecutablePath(const QString & path);
	bool isRunning() const;
	/// Starts a worker process. Returns false only for local setup failures.
	bool start(
		const HighResModGenerator::Options & options,
		const QString & outputDirectory,
		const QString & logPath,
		const QString & csvPath,
		QString & error
	);
	void cancel();

signals:
	void progressUpdated(int percent, const QString & status);
	void progressDetailsUpdated(int completed, int total, qint64 remainingMs, double acceleration);
	void resourceGenerated(const QString & resourceName, int resourceType, int scale);
	void logMessage(const QString & message);
	void generationFinished(const QString & modId);
	void generationFailed(const QString & message);
	void generationCanceled();
	void processStopped();

private:
	void readStandardOutput();
	void readStandardError();
	void processFinished(int exitCode, QProcess::ExitStatus exitStatus);
	void handleEvent(const QJsonObject & event);
	void removeCancelFile();

	QProcess process;
	QTemporaryFile * resourceFile = nullptr;
	QString executable;
	QString cancelFile;
	QByteArray outputBuffer;
	bool terminalEventReceived = false;
	bool cancellationRequested = false;
	bool startupFailed = false;
};
