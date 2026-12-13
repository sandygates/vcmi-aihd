/*
 * HighResDialogHelpers.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "HighResDialogHelpers.h"
#include "../dialog/HighResModDialog.h"
#include "../widgets/HighResWidgets.h"

#include "../../../client/filters/xBRZ/xbrz.h"
#include "../../../lib/VCMIDirs.h"
#include "../../../vcmiqt/convpathqstring.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>

#include <algorithm>

namespace HighResUi
{
namespace
{
int deferredLauncherQuits = 0;
bool restoreQuitOnLastWindowClosed = true;
}

void revealInFileBrowser(const QString & path)
{
	const QFileInfo info(path);
#if defined(Q_OS_WIN)
	if(info.isDir())
	{
		QProcess::startDetached(
			QStringLiteral("explorer.exe"),
			{QDir::toNativeSeparators(info.absoluteFilePath())}
		);
	}
	else
	{
		QProcess::startDetached(
			QStringLiteral("explorer.exe"),
			{QStringLiteral("/select,"), QDir::toNativeSeparators(info.absoluteFilePath())}
		);
	}
#else
	QDesktopServices::openUrl(QUrl::fromLocalFile(
		info.isDir() ? info.absoluteFilePath() : info.absolutePath()
	));
#endif
}

void retainApplicationForBackgroundTask()
{
	if(deferredLauncherQuits++ != 0)
		return;

	restoreQuitOnLastWindowClosed = QApplication::quitOnLastWindowClosed();
	QApplication::setQuitOnLastWindowClosed(false);
}

void releaseApplicationAfterBackgroundTask()
{
	if(--deferredLauncherQuits != 0)
		return;

	QApplication::setQuitOnLastWindowClosed(restoreQuitOnLastWindowClosed);
	QTimer::singleShot(
		0,
		qApp,
		[]()
		{
			const auto widgets = QApplication::topLevelWidgets();
			const bool hasVisibleWindow = std::any_of(
				widgets.begin(),
				widgets.end(),
				[](const QWidget * widget)
				{
					return widget->isVisible();
				}
			);
			if(!hasVisibleWindow)
				qApp->quit();
		}
	);
}

QString generationLogDirectory()
{
	const QDir directory(pathToQString(
		VCMIDirs::get().userLogsPath() / "highres-generation"
	));
	QDir().mkpath(directory.absolutePath());
	return directory.absolutePath();
}

QString algorithmTreeKey(HDAlgorithm algorithm)
{
	switch(algorithm)
	{
	case HDAlgorithm::XBRZ:
		return QStringLiteral("xbrz");
	case HDAlgorithm::REALESRGAN:
		return QStringLiteral("realesrgan");
	}
	return QStringLiteral("xbrz");
}

QString algorithmDisplayName(HDAlgorithm algorithm)
{
	switch(algorithm)
	{
	case HDAlgorithm::XBRZ:
		return QStringLiteral("xBRZ");
	case HDAlgorithm::REALESRGAN:
		return QStringLiteral("Real-ESRGAN");
	}
	return QStringLiteral("xBRZ");
}

HDAlgorithm algorithmFromTreeKey(const QString & key, HDAlgorithm fallback)
{
	const QString normalized = key.trimmed().toLower();
	if(normalized == QStringLiteral("xbrz") || normalized == QStringLiteral("xsrz"))
		return HDAlgorithm::REALESRGAN;
	if(normalized == QStringLiteral("realesrgan"))
		return HDAlgorithm::REALESRGAN;
	return fallback;
}

QColor algorithmColor(HDAlgorithm algorithm)
{
	switch(algorithm)
	{
	case HDAlgorithm::XBRZ:
		return QColor(190, 145, 0);
	case HDAlgorithm::REALESRGAN:
		return QColor(Qt::black);
	}
	return QColor(190, 145, 0);
}

QColor excludedResourceColor()
{
	return QColor(190, 145, 0);
}

bool resourceNameLess(const std::string & lhs, const std::string & rhs)
{
	const int comparison = QString::fromStdString(lhs).compare(QString::fromStdString(rhs), Qt::CaseInsensitive);
	return comparison != 0 ? comparison < 0 : lhs < rhs;
}

QString resourceCacheKey(const ResourcePath & resource)
{
	return QString::fromStdString(resource.getName()).toUpper() + QLatin1Char('|') + QString::number(static_cast<int>(resource.getType()));
}

QString resourceWebId(const ResourcePath & resource)
{
	return QStringLiteral("r") + QString::fromLatin1(
		resourceCacheKey(resource).toUtf8().toBase64(
			QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals
		)
	);
}

QString categoryPathKey(const HighResGeneration::ResourceCategoryPath & path)
{
	QStringList components;
	for(const QString & component : path)
		components.push_back(component);
	return components.join(QChar(0x1f));
}

QString categoryPathDisplayName(const HighResGeneration::ResourceCategoryPath & path)
{
	QStringList components;
	for(const QString & component : path)
		components.push_back(component);
	return components.join(QStringLiteral(" / "));
}

QString categoryPathDirectoryName(const HighResGeneration::ResourceCategoryPath & path)
{
	QStringList components;
	for(const QString & component : path)
	{
		QString slug;
		for(const QChar character : component.toLower())
		{
			const ushort value = character.unicode();
			if((value >= 'a' && value <= 'z') || (value >= '0' && value <= '9'))
			{
				slug.push_back(character);
			}
			else if(!slug.isEmpty() && slug.back() != QLatin1Char('-'))
			{
				slug.push_back(QLatin1Char('-'));
			}
		}
		while(slug.endsWith(QLatin1Char('-')))
			slug.chop(1);
		components.push_back(slug.isEmpty() ? QStringLiteral("category") : slug);
	}

	QString readablePath = components.join(QStringLiteral("--")).left(180);
	while(readablePath.endsWith(QLatin1Char('-')))
		readablePath.chop(1);
	if(readablePath.isEmpty())
		readablePath = QStringLiteral("category");
	if(path.size() == 1
		&& components.front() != QStringLiteral("category")
		&& path.front().trimmed().toLower() == components.front())
	{
		return components.front();
	}
	// The hash preserves distinct full paths when their readable labels sanitize to the same text.
	const QString hash = QString::fromLatin1(
		QCryptographicHash::hash(
			categoryPathKey(path).toUtf8(),
			QCryptographicHash::Sha1
		).toHex().left(12)
	);
	return readablePath + QLatin1Char('-') + hash;
}

QStringList resourceKeysFromMimeData(const QMimeData * mimeData)
{
	if(!mimeData || !mimeData->hasFormat(ResourceMimeType))
		return {};

	const QJsonDocument document = QJsonDocument::fromJson(mimeData->data(ResourceMimeType));
	if(!document.isArray())
		return {};

	QStringList result;
	for(const QJsonValue & value : document.array())
	{
		const QString key = value.toString();
		if(!key.isEmpty() && !result.contains(key))
			result.push_back(key);
	}
	return result;
}

QImage imageWithCheckerboard(const QImage & image)
{
	if(image.isNull())
		return {};

	QImage canvas(image.size(), QImage::Format_ARGB32_Premultiplied);
	QPainter painter(&canvas);
	constexpr int checkerSize = 8;
	const QColor light(245, 245, 245);
	const QColor dark(220, 220, 220);
	painter.fillRect(canvas.rect(), light);
	for(int y = 0; y < canvas.height(); y += checkerSize)
	{
		for(int x = 0; x < canvas.width(); x += checkerSize)
		{
			if(((x / checkerSize) + (y / checkerSize)) % 2 == 0)
				continue;
			painter.fillRect(x, y, checkerSize, checkerSize, dark);
		}
	}
	painter.drawImage(0, 0, image);
	return canvas;
}

QImage scaleWithXbrz(const QImage & source, int factor)
{
	factor = std::clamp(factor, 2, xbrz::SCALE_FACTOR_MAX);
	const QImage input = source.convertToFormat(QImage::Format_ARGB32);
	QImage result(input.width() * factor, input.height() * factor, QImage::Format_ARGB32);
	if(input.isNull() || result.isNull())
		return {};

	xbrz::scale(
		static_cast<size_t>(factor),
		reinterpret_cast<const uint32_t *>(input.constBits()),
		reinterpret_cast<uint32_t *>(result.bits()),
		input.width(),
		input.height(),
		xbrz::ColorFormat::ARGB
	);
	return result;
}

QStringList parseCsvLine(const QString & line)
{
	QStringList fields;
	QString current;
	bool quoted = false;
	for(int index = 0; index < line.size(); ++index)
	{
		const QChar character = line[index];
		if(character == '"')
		{
			if(quoted && index + 1 < line.size() && line[index + 1] == '"')
			{
				current += '"';
				++index;
			}
			else
			{
				quoted = !quoted;
			}
		}
		else if(character == ',' && !quoted)
		{
			fields.push_back(current);
			current.clear();
		}
		else
		{
			current += character;
		}
	}
	fields.push_back(current);
	return fields;
}

QString formatEstimatedSize(qint64 bytes)
{
	if(bytes < 1024)
		return HighResModDialog::tr("%1 B").arg(bytes);
	if(bytes < 1024ll * 1024)
		return HighResModDialog::tr("%1 KiB").arg(QString::number(bytes / 1024.0, 'f', 1));
	if(bytes < 1024ll * 1024 * 1024)
		return HighResModDialog::tr("%1 MiB").arg(QString::number(bytes / (1024.0 * 1024.0), 'f', 1));
	return HighResModDialog::tr("%1 GiB").arg(QString::number(bytes / (1024.0 * 1024.0 * 1024.0), 'f', 2));
}

QString formatEstimatedDuration(qint64 milliseconds)
{
	const qint64 seconds = std::max<qint64>(0, milliseconds / 1000);
	const qint64 hours = seconds / 3600;
	const qint64 minutes = (seconds % 3600) / 60;
	const qint64 remainingSeconds = seconds % 60;
	if(hours > 0)
	{
		return HighResModDialog::tr("%1:%2:%3")
			.arg(hours)
			.arg(minutes, 2, 10, QChar('0'))
			.arg(remainingSeconds, 2, 10, QChar('0'));
	}
	return HighResModDialog::tr("%1:%2")
		.arg(minutes)
		.arg(remainingSeconds, 2, 10, QChar('0'));
}

QString formatRunStartTime(const QDateTime & time)
{
	if(!time.isValid())
		return HighResModDialog::tr("unknown");
	const QLocale locale;
	return locale.toString(time.date(), QLocale::ShortFormat)
		+ QLatin1Char(' ')
		+ locale.toString(time.time(), QLocale::LongFormat);
}
}
