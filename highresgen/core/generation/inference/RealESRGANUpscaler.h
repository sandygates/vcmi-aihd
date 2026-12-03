/*
 * RealESRGANUpscaler.h, part of VCMI engine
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

class RealESRGANUpscaler
{
public:
	using CancellationCheck = std::function<bool()>;

	RealESRGANUpscaler();
	~RealESRGANUpscaler();

	RealESRGANUpscaler(const RealESRGANUpscaler &) = delete;
	RealESRGANUpscaler & operator=(const RealESRGANUpscaler &) = delete;

	bool load(const QString & modelDirectory, QString & error);
	bool load(
		const QString & modelDirectory,
		const QString & modelName,
		int gpuDevice,
		QString & error
	);
	bool isReady() const;
	bool isCpu() const;
	int threadCount() const;
	QString deviceName() const;
	QString fallbackReason() const;
	QImage upscale(const QImage & source, QString & error, const CancellationCheck & isCanceled = {});

private:
	struct Impl;
	std::unique_ptr<Impl> impl;
};
