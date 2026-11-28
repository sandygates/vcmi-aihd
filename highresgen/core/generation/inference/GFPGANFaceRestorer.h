/*
 * GFPGANFaceRestorer.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <QImage>
#include <QString>

#include <functional>
#include <memory>

class GFPGANFaceRestorer
{
public:
	using CancellationCheck = std::function<bool()>;

	enum class EDevice
	{
		AUTO,
		GPU,
		CPU
	};

	struct RestoreResult
	{
		QImage image;
		bool applied = false;
	};

	GFPGANFaceRestorer();
	~GFPGANFaceRestorer();

	GFPGANFaceRestorer(const GFPGANFaceRestorer &) = delete;
	GFPGANFaceRestorer & operator=(const GFPGANFaceRestorer &) = delete;

	static QString findModelPath(const QString & backendPath);
	static QString modelDisplayName(const QString & modelPath);
	static QString deviceName(EDevice device);
	static bool isSupported();

	bool load(const QString & modelPath, EDevice device, QString & error);
	bool load(const QString & modelPath, QString & error);
	bool isReady() const;
	QString modelPath() const;
	QString executionProvider() const;

	RestoreResult restore(
		const QImage & source,
		QString & error,
		const CancellationCheck & isCanceled = {}
	);

private:
	struct Impl;
	std::unique_ptr<Impl> impl;
};
