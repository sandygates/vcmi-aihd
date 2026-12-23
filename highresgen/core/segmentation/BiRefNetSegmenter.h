/*
 * BiRefNetSegmenter.h, part of VCMI engine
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

#include <memory>

/// Runs in-process BiRefNet ONNX foreground matting (CPU default, optional DirectML via env).
class BiRefNetSegmenter
{
public:
	BiRefNetSegmenter();
	~BiRefNetSegmenter();

	BiRefNetSegmenter(const BiRefNetSegmenter &) = delete;
	BiRefNetSegmenter & operator=(const BiRefNetSegmenter &) = delete;

	/// Returns true when compiled with in-process ONNX Runtime support.
	static bool isRuntimeAvailable();

	/// Locates a BiRefNet ONNX model file (e.g. "birefnet-portrait" or "birefnet-general").
	static QString findModelPath(
		const QString & buildRoot,
		const QString & modelName
	);

	/// Predicts a Grayscale8 foreground alpha mask matching source.size().
	QImage predictAlpha(
		const QImage & source,
		const QString & modelPath,
		QString & providerOut,
		QString & error
	);

private:
	struct Impl;
	std::unique_ptr<Impl> impl;
};
