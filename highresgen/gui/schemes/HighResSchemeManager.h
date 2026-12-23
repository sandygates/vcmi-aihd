/*
 * HighResSchemeManager.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */

#pragma once

#include "../../core/generation/HighResModGenerator.h"

#include <QHash>
#include <QObject>
#include <QString>
#include <QUrl>
#include <QVector>

class QProcess;
class QTimer;

/// Owns the model scheme catalog, local installation state, and verified downloads.
class HighResSchemeManager final : public QObject
{
	Q_OBJECT

public:
	enum class EState
	{
		BUILT_IN,
		READY,
		NOT_INSTALLED,
		MISSING_FILES,
		DOWNLOADING,
		ERROR,
	};

	struct SchemeFile
	{
		QString fileName;
		QUrl primaryUrl;
		QUrl fallbackUrl;
		QString sha256;
		qint64 bytes = 0;
	};

	struct Scheme
	{
		HighResModGenerator::EAlgorithm algorithm;
		QString id;
		QString name;
		QString summary;
		QString requirements;
		QString features;
		QString speed;
		QString quality;
		QString tags;
		QString modelName;
		QString sourceUrl;
		QString licenseNote;
		bool builtIn = false;
		bool isRefineAddon = false;
		QVector<SchemeFile> files;

		qint64 downloadBytes() const;
	};

	struct Status
	{
		Scheme scheme;
		EState state = EState::NOT_INSTALLED;
		int installedFiles = 0;
		int totalFiles = 0;
		qint64 installedBytes = 0;
		qint64 downloadBytes = 0;
		int progress = -1;
		QString message;
	};

	explicit HighResSchemeManager(QObject * parent = nullptr);
	~HighResSchemeManager() override;

	const QVector<Scheme> & schemes() const;
	const Scheme * schemeForAlgorithm(HighResModGenerator::EAlgorithm algorithm) const;
	const Scheme * schemeById(const QString & id) const;
	Status statusForAlgorithm(HighResModGenerator::EAlgorithm algorithm) const;
	Status statusById(const QString & id) const;
	QVector<Status> statuses() const;
	bool isReady(HighResModGenerator::EAlgorithm algorithm) const;
	bool isSchemeReady(const QString & schemeId) const;

	static QString flux2SchemeId();
	static QString qwen21SchemeId();
	static QString birefnetSchemeId();
	static bool usesComfyRuntime(const Scheme & scheme);
	bool hasAnyComfySchemeReady() const;

	QString modelDirectoryFor(HighResModGenerator::EAlgorithm algorithm) const;
	QString modelDirectoryForScheme(const QString & schemeId) const;
	QString flux2ModelsDirectory() const;
	QString flux2ComfyDirectory() const;
	QString flux2PythonExecutable() const;
	QString modelDirectory() const;
	bool setModelDirectory(const QString & path, QString & error);
	bool install(const QString & schemeId, QString & error);
	void cancel(const QString & schemeId);
	bool remove(const QString & schemeId, QString & error);
	bool isDownloading() const;
	QString activeSchemeId() const;
	void retranslateCatalog();

signals:
	void schemesChanged();
	void modelDirectoryChanged(const QString & path);
	void downloadProgress(const QString & id, qint64 received, qint64 total);
	void downloadFinished(const QString & id);
	void downloadFailed(const QString & id, const QString & error);

private:
	void buildCatalog();
	void refreshBundledSchemeState();
	QString builtInModelDirectory(HighResModGenerator::EAlgorithm algorithm) const;
	static QString defaultModelDirectory();
	Status computeStatus(const Scheme & scheme) const;
	bool checkDiskSpace(const Scheme & scheme, QString & error) const;
	void startFileRequest();
	void finishProcess(QProcess * process, int exitCode, bool normalExit);
	void completeFile();
	void finishSchemeInstall();
	bool startPythonRuntimeSetup(const Scheme & scheme);
	void appendPythonRuntimeOutput();
	void finishPythonRuntimeSetup(
		int exitCode,
		bool normalExit,
		const QString & errorOutput
	);
	void failActiveDownload(const QString & error);
	void abortActiveDownload();
	void updateActiveProgress();
	bool seedVr2RuntimeReady() const;
	bool kandinskyRuntimeReady() const;
	bool flux2RuntimeReady() const;
	bool runtimeReadyFor(const Scheme & scheme) const;
	static bool requiresPythonRuntime(const Scheme & scheme);
	static QString runtimeDirectoryName(const Scheme & scheme);
	QString partPath(const SchemeFile & file) const;
	QString partPathForActive() const;
	static QString hashFile(const QString & path);
	static bool fileMatches(const QString & path, const SchemeFile & file);

	QVector<Scheme> catalog;
	QString modelsDirectory;
	QHash<QString, QString> errors;
	QProcess * activeProcess = nullptr;
	QTimer * progressTimer = nullptr;
	QString activeId;
	int activeFileIndex = -1;
	int activeUrlAttempt = 0;
	qint64 activeCompletedBytes = 0;
	qint64 activeCurrentBytes = 0;
	qint64 activeTotalBytes = 0;
	bool installingRuntime = false;
	QString runtimeStatusMessage;
	QString runtimeStdoutBuffer;
};
