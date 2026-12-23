/*
 * HighResLocalization.h, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

namespace HighResLocalization
{
enum class ResolutionSource
{
	CommandLine,
	SavedPreference,
	LauncherConfig,
	SystemLocale,
	FallbackEnglish,
};

struct LanguageInfo
{
	QString identifier;
	QString nativeName;
	QString englishName;
	QString localeName;
};

struct ResolutionResult
{
	QString preference;
	QString languageId;
	ResolutionSource source = ResolutionSource::FallbackEnglish;
	bool translationLoaded = false;
	QString translationPath;
};

/// Returns languages available to the Qt GUI (English plus every VCMI language with a .qm file).
QVector<LanguageInfo> availableLanguages();

/// Maps a VCMI identifier, IETF tag, or locale string to a VCMI language identifier.
QString normalizeLanguageTag(const QString & rawTag);

/// Reads VCMI Launcher's configured language from settings.json, or empty if unset.
QString readLauncherLanguage();

/// Detects the preferred VCMI language from the operating system locale.
QString detectSystemLanguage();

/// Reads or persists the user's language preference ("auto", "launcher", "system", or language id).
QString savedLanguagePreference();
void saveLanguagePreference(const QString & preference);

/// Extracts --language / --lang override from command-line arguments.
QString commandLineLanguageOverride(const QStringList & arguments);

/// Initializes the active QTranslator at startup from CLI, saved preference, launcher config, or OS locale.
ResolutionResult initializeFromEnvironment(const QStringList & arguments);

/// Switches the active QTranslator at runtime and optionally persists the preference.
ResolutionResult applyLanguagePreference(const QString & preference, bool persist);

/// Returns the currently active language resolution state.
ResolutionResult currentState();

/// Returns the native display name for a VCMI language identifier.
QString languageDisplayName(const QString & languageId);

/// Returns a short diagnostic name for a ResolutionSource.
QString resolutionSourceName(ResolutionSource source);
}
