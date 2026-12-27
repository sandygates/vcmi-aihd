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
	enum class EKind
	{
		ENVIRONMENT,
		RUNTIME,
		UPSCALE,
		REFINE,
	};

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
		EKind kind = EKind::UPSCALE;
		HighResModGenerator::EAlgorithm algorithm =
			HighResModGenerator::EAlgorithm::REALESRGAN;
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
		bool systemRequirement = false;
		qint64 estimatedRuntimeBytes = 0;
		qint64 estimatedRuntimeTempBytes = 0;
		QStringList dependencies;
		QVector<SchemeFile> files;

		qint64 downloadBytes() const;
		bool isUpscaleScheme() const;
		bool isRefineAddon() const;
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
		bool canInstall = false;
		bool canRemove = false;
		bool installStandaloneAction = false;
		QStringList missingDependencies;
		QString message;
	};

	struct DiskSpaceRequirement
	{
		qint64 downloadBytes = 0;
		qint64 runtimeBytes = 0;
		qint64 peakWorkingBytes = 0;
		qint64 totalRequiredBytes = 0;
		qint64 availableBytes = -1;
		bool storageAvailable = false;
		bool sufficient = true;
		QString volumeLabel;
		QStringList planSchemeIds;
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

	static QString nvidiaDriverSchemeId();
	static QString pythonRuntimeSchemeId();
	static QString comfyRuntimeSchemeId();
	static QString flux2SchemeId();
	static QString qwenEdit2511SchemeId();
	static QString qwen21SchemeId();
	static QString birefnetSchemeId();
	static bool usesComfyRuntime(const Scheme & scheme);
	bool hasAnyComfySchemeReady() const;

	QStringList missingDependencies(const QString & schemeId) const;
	QStringList directDependents(const QString & schemeId) const;
	QStringList installedDependents(const QString & schemeId) const;
	DiskSpaceRequirement estimateDiskSpaceForScheme(const QString & schemeId) const;
	DiskSpaceRequirement estimateDiskSpaceForPlan(const QStringList & plan) const;
	void refreshSystemRequirements();

	QString modelDirectoryFor(HighResModGenerator::EAlgorithm algorithm) const;
	QString modelDirectoryForScheme(const QString & schemeId) const;
	QString pythonRuntimeExecutable() const;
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
	struct SystemGpuProbe
	{
		bool checked = false;
		bool available = false;
		bool driverSupported = false;
		QString gpuName;
		QString driverVersion;
		QString vramText;
	};

	struct SystemPythonProbe
	{
		bool checked = false;
		bool available = false;
		QString executable;
		QString version;
	};

	void buildCatalog();
	void refreshBundledSchemeState();
	void probeSystemRequirements();
	QString builtInModelDirectory(HighResModGenerator::EAlgorithm algorithm) const;
	static QString defaultModelDirectory();
	bool ownComponentsReady(const Scheme & scheme) const;
	bool hasInstalledContent(const Scheme & scheme) const;
	QStringList resolveInstallOrder(const QString & schemeId) const;
	Status computeStatus(const Scheme & scheme) const;
	bool checkDiskSpaceForPlan(const QStringList & plan, QString & error) const;
	bool beginInstallSingle(const QString & schemeId, QString & error);
	void startFileRequest();
	void finishProcess(QProcess * process, int exitCode, bool normalExit);
	void completeFile();
	void finishSchemeInstall();
	bool startPythonStandaloneExtract(const Scheme & scheme);
	bool finishPythonStandaloneExtract(
		int exitCode,
		bool normalExit,
		const QString & errorOutput
	);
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
	bool managedPythonRuntimeReady() const;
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
	SystemGpuProbe gpuProbe;
	SystemPythonProbe pythonProbe;
	QProcess * activeProcess = nullptr;
	QTimer * progressTimer = nullptr;
	QString activeId;
	QStringList pendingInstallQueue;
	int activeFileIndex = -1;
	int activeUrlAttempt = 0;
	qint64 activeCompletedBytes = 0;
	qint64 activeCurrentBytes = 0;
	qint64 activeTotalBytes = 0;
	bool installingRuntime = false;
	bool extractingPython = false;
	QString runtimeStatusMessage;
	QString runtimeStdoutBuffer;
};
