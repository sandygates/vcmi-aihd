/*
 * HighResLocalization.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "StdInc.h"

#include "HighResLocalization.h"

#include "../../../lib/VCMIDirs.h"
#include "../../../lib/json/JsonNode.h"
#include "../../../lib/logging/CLogger.h"
#include "../../../lib/texts/Languages.h"
#include "../../../vcmiqt/convpathqstring.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QLocale>
#include <QSettings>
#include <QTranslator>

#include <memory>

namespace HighResLocalization
{
namespace
{
constexpr auto settingsOrganization = "VCMI";
constexpr auto settingsApplication = "HighResGenerator";
constexpr auto languageSettingKey = "ui/language";

std::unique_ptr<QTranslator> activeTranslator;
bool translatorInstalled = false;
ResolutionResult activeState{
	QStringLiteral("auto"),
	QStringLiteral("english"),
	ResolutionSource::FallbackEnglish,
	true,
	{},
};

QString translationFilePathForLanguage(const QString & languageId)
{
	if(languageId.isEmpty() || languageId == QStringLiteral("english"))
		return {};

	const QString resourcePath = QStringLiteral(":/highres/translation/%1.qm").arg(languageId);
	if(QFile::exists(resourcePath))
		return resourcePath;

	const QString diskPath = QDir(QCoreApplication::applicationDirPath())
		.filePath(QStringLiteral("translation/%1.qm").arg(languageId));
	if(QFile::exists(diskPath))
		return diskPath;

	return {};
}

bool hasTranslationForLanguage(const QString & languageId)
{
	return languageId == QStringLiteral("english")
		|| !translationFilePathForLanguage(languageId).isEmpty();
}

QString localeNameForLanguage(const QString & languageId)
{
	for(const auto & entry : Languages::getLanguageList())
	{
		if(QString::fromStdString(entry.identifier) == languageId)
			return QString::fromStdString(entry.localeName);
	}
	return QStringLiteral("en_US");
}

QString normalizePreference(const QString & rawPreference)
{
	const QString trimmed = rawPreference.trimmed().toLower();
	if(trimmed.isEmpty() || trimmed == QStringLiteral("auto"))
		return QStringLiteral("auto");
	if(trimmed == QStringLiteral("launcher"))
		return QStringLiteral("launcher");
	if(trimmed == QStringLiteral("system"))
		return QStringLiteral("system");
	const QString normalized = normalizeLanguageTag(trimmed);
	return normalized.isEmpty() ? QStringLiteral("auto") : normalized;
}

ResolutionResult applyResolvedLanguage(
	const QString & preference,
	const QString & resolvedLanguageId,
	ResolutionSource source
)
{
	const QString targetLanguageId = resolvedLanguageId.isEmpty()
		? QStringLiteral("english")
		: resolvedLanguageId;

	if(translatorInstalled && activeTranslator && QCoreApplication::instance() != nullptr)
	{
		QCoreApplication::removeTranslator(activeTranslator.get());
		translatorInstalled = false;
	}
	activeTranslator.reset();

	ResolutionResult result;
	result.preference = preference;
	result.languageId = targetLanguageId;
	result.source = source;

	QLocale::setDefault(QLocale(localeNameForLanguage(targetLanguageId)));

	if(targetLanguageId == QStringLiteral("english"))
	{
		result.translationLoaded = true;
		activeState = result;
		logGlobal->info(
			"Qt GUI localization active: language=english preference=%s source=%s",
			result.preference.toStdString(),
			resolutionSourceName(result.source).toStdString()
		);
		return result;
	}

	const QString qmPath = translationFilePathForLanguage(targetLanguageId);
	if(qmPath.isEmpty())
	{
		logGlobal->warn(
			"Qt GUI translation file not found for language '%s' (source=%s); falling back to English",
			targetLanguageId.toStdString(),
			resolutionSourceName(source).toStdString()
		);
		result.languageId = QStringLiteral("english");
		result.translationLoaded = false;
		QLocale::setDefault(QLocale(QStringLiteral("en_US")));
		activeState = result;
		return result;
	}

	auto translator = std::make_unique<QTranslator>();
	if(!translator->load(qmPath))
	{
		logGlobal->error(
			"Failed to load Qt GUI translation file: %s",
			qmPath.toStdString()
		);
		result.languageId = QStringLiteral("english");
		result.translationLoaded = false;
		QLocale::setDefault(QLocale(QStringLiteral("en_US")));
		activeState = result;
		return result;
	}

	if(QCoreApplication::instance() != nullptr && QCoreApplication::installTranslator(translator.get()))
	{
		activeTranslator = std::move(translator);
		translatorInstalled = true;
		result.translationLoaded = true;
		result.translationPath = qmPath;
	}
	else
	{
		logGlobal->error(
			"Failed to install Qt GUI translator for: %s",
			qmPath.toStdString()
		);
		result.languageId = QStringLiteral("english");
		result.translationLoaded = false;
		QLocale::setDefault(QLocale(QStringLiteral("en_US")));
	}

	activeState = result;
	logGlobal->info(
		"Qt GUI localization active: language=%s preference=%s source=%s file=%s",
		result.languageId.toStdString(),
		result.preference.toStdString(),
		resolutionSourceName(result.source).toStdString(),
		result.translationPath.toStdString()
	);
	return result;
}

ResolutionResult resolveAndApply(
	const QString & preference,
	bool fromCommandLine
)
{
	const QString normalizedPref = normalizePreference(preference);

	if(normalizedPref != QStringLiteral("auto")
		&& normalizedPref != QStringLiteral("launcher")
		&& normalizedPref != QStringLiteral("system"))
	{
		return applyResolvedLanguage(
			normalizedPref,
			normalizedPref,
			fromCommandLine ? ResolutionSource::CommandLine : ResolutionSource::SavedPreference
		);
	}

	if(normalizedPref == QStringLiteral("auto") || normalizedPref == QStringLiteral("launcher"))
	{
		const QString launcherLanguage = readLauncherLanguage();
		if(!launcherLanguage.isEmpty())
		{
			return applyResolvedLanguage(
				normalizedPref,
				launcherLanguage,
				ResolutionSource::LauncherConfig
			);
		}
	}

	const QString systemLanguage = detectSystemLanguage();
	if(!systemLanguage.isEmpty())
	{
		return applyResolvedLanguage(
			normalizedPref,
			systemLanguage,
			ResolutionSource::SystemLocale
		);
	}

	return applyResolvedLanguage(
		normalizedPref,
		QStringLiteral("english"),
		ResolutionSource::FallbackEnglish
	);
}
}

QVector<LanguageInfo> availableLanguages()
{
	QVector<LanguageInfo> result;
	for(const auto & entry : Languages::getLanguageList())
	{
		const QString id = QString::fromStdString(entry.identifier);
		if(!hasTranslationForLanguage(id))
			continue;

		LanguageInfo info;
		info.identifier = id;
		info.englishName = QString::fromStdString(entry.nameEnglish);
		info.nativeName = id == QStringLiteral("tchinese")
			? QStringLiteral("繁體中文")
			: QString::fromStdString(entry.nameNative);
		info.localeName = QString::fromStdString(entry.localeName);
		result.push_back(std::move(info));
	}

	std::stable_sort(
		result.begin(),
		result.end(),
		[](const LanguageInfo & lhs, const LanguageInfo & rhs)
		{
			if(lhs.identifier == QStringLiteral("english"))
				return true;
			if(rhs.identifier == QStringLiteral("english"))
				return false;
			return lhs.identifier < rhs.identifier;
		}
	);
	return result;
}

QString normalizeLanguageTag(const QString & rawTag)
{
	QString tag = rawTag.trimmed().toLower();
	if(tag.isEmpty())
		return {};
	tag.replace(QLatin1Char('_'), QLatin1Char('-'));

	for(const auto & entry : Languages::getLanguageList())
	{
		const QString id = QString::fromStdString(entry.identifier).toLower();
		const QString ietf = QString::fromStdString(entry.tagIETF).toLower();
		QString locale = QString::fromStdString(entry.localeName).toLower();
		locale.replace(QLatin1Char('_'), QLatin1Char('-'));

		if(tag == id || tag == ietf || tag == locale)
			return QString::fromStdString(entry.identifier);
	}

	if(tag.startsWith(QStringLiteral("zh-hant"))
		|| tag.startsWith(QStringLiteral("zh-tw"))
		|| tag.startsWith(QStringLiteral("zh-hk"))
		|| tag.startsWith(QStringLiteral("zh-mo")))
	{
		return QStringLiteral("tchinese");
	}
	if(tag == QStringLiteral("zh")
		|| tag.startsWith(QStringLiteral("zh-hans"))
		|| tag.startsWith(QStringLiteral("zh-cn"))
		|| tag.startsWith(QStringLiteral("zh-sg")))
	{
		return QStringLiteral("chinese");
	}

	const QString primary = tag.section(QLatin1Char('-'), 0, 0);
	if(primary.isEmpty())
		return {};

	if(primary == QStringLiteral("no"))
		return QStringLiteral("norwegian");

	for(const auto & entry : Languages::getLanguageList())
	{
		const QString ietfPrimary = QString::fromStdString(entry.tagIETF)
			.toLower()
			.section(QLatin1Char('-'), 0, 0);
		if(ietfPrimary == primary)
			return QString::fromStdString(entry.identifier);
	}

	return {};
}

QString readLauncherLanguage()
{
	const QString settingsPath = pathToQString(
		VCMIDirs::get().userConfigPath() / "settings.json"
	);
	QFile file(settingsPath);
	if(!file.exists() || !file.open(QIODevice::ReadOnly))
		return {};

	const QByteArray bytes = file.readAll();
	if(bytes.isEmpty())
		return {};

	try
	{
		const JsonNode root(
			bytes.constData(),
			static_cast<size_t>(bytes.size()),
			settingsPath.toStdString()
		);
		if(root.isStruct())
		{
			const JsonNode & general = root["general"];
			if(general.isStruct() && general["language"].isString())
			{
				const QString configured = normalizeLanguageTag(
					QString::fromStdString(general["language"].String())
				);
				if(!configured.isEmpty())
					return configured;
			}

			const JsonNode & launcher = root["launcher"];
			if(launcher.isStruct() && launcher["setupCompleted"].isBool()
				&& launcher["setupCompleted"].Bool())
			{
				// VCMI omits general.language when it matches the schema default ("english").
				return QStringLiteral("english");
			}
		}
	}
	catch(const std::exception & exception)
	{
		logGlobal->warn(
			"Failed to parse VCMI launcher settings '%s': %s",
			settingsPath.toStdString(),
			exception.what()
		);
	}
	return {};
}

QString detectSystemLanguage()
{
	QStringList candidates = QLocale::system().uiLanguages();
	const QString systemName = QLocale::system().name();
	if(!systemName.isEmpty() && !candidates.contains(systemName))
		candidates.push_back(systemName);

	QString firstRecognized;
	for(const QString & candidate : candidates)
	{
		const QString languageId = normalizeLanguageTag(candidate);
		if(languageId.isEmpty())
			continue;
		if(firstRecognized.isEmpty())
			firstRecognized = languageId;
		if(hasTranslationForLanguage(languageId))
			return languageId;
	}
	return firstRecognized.isEmpty() ? QStringLiteral("english") : firstRecognized;
}

QString savedLanguagePreference()
{
	QSettings settings(
		QString::fromLatin1(settingsOrganization),
		QString::fromLatin1(settingsApplication)
	);
	return normalizePreference(
		settings.value(QString::fromLatin1(languageSettingKey), QStringLiteral("auto")).toString()
	);
}

void saveLanguagePreference(const QString & preference)
{
	QSettings settings(
		QString::fromLatin1(settingsOrganization),
		QString::fromLatin1(settingsApplication)
	);
	settings.setValue(
		QString::fromLatin1(languageSettingKey),
		normalizePreference(preference)
	);
}

QString commandLineLanguageOverride(const QStringList & arguments)
{
	for(int index = 1; index < arguments.size(); ++index)
	{
		const QString & arg = arguments.at(index);
		if((arg == QStringLiteral("--language") || arg == QStringLiteral("--lang"))
			&& index + 1 < arguments.size())
		{
			return arguments.at(index + 1).trimmed();
		}
		if(arg.startsWith(QStringLiteral("--language=")))
			return arg.mid(11).trimmed();
		if(arg.startsWith(QStringLiteral("--lang=")))
			return arg.mid(7).trimmed();
	}
	return {};
}

ResolutionResult initializeFromEnvironment(const QStringList & arguments)
{
	const QString cliOverride = commandLineLanguageOverride(arguments);
	if(!cliOverride.isEmpty())
		return resolveAndApply(cliOverride, true);

	return resolveAndApply(savedLanguagePreference(), false);
}

ResolutionResult applyLanguagePreference(const QString & preference, bool persist)
{
	const QString normalized = normalizePreference(preference);
	if(persist)
		saveLanguagePreference(normalized);
	return resolveAndApply(normalized, false);
}

ResolutionResult currentState()
{
	return activeState;
}

QString languageDisplayName(const QString & languageId)
{
	if(languageId == QStringLiteral("tchinese"))
		return QStringLiteral("繁體中文");
	for(const auto & entry : Languages::getLanguageList())
	{
		if(QString::fromStdString(entry.identifier) == languageId)
			return QString::fromStdString(entry.nameNative);
	}
	return languageId;
}

QString resolutionSourceName(ResolutionSource source)
{
	switch(source)
	{
	case ResolutionSource::CommandLine:
		return QStringLiteral("cli");
	case ResolutionSource::SavedPreference:
		return QStringLiteral("setting");
	case ResolutionSource::LauncherConfig:
		return QStringLiteral("launcher");
	case ResolutionSource::SystemLocale:
		return QStringLiteral("system");
	case ResolutionSource::FallbackEnglish:
		return QStringLiteral("fallback");
	}
	return QStringLiteral("unknown");
}
}
