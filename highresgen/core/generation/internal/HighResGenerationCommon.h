#pragma once

// Shared private dependencies for the split HighResModGenerator implementation.
#include "../HighResModGenerator.h"
#include "HighResGenerationInternal.h"
#include "../../composition/CutoutBoundaryConfig.h"
#include "../../composition/FlagPortComposer.h"
#include "../../composition/FlagPortMaskBuilder.h"
#include "../../composition/ForegroundComposer.h"
#include "../../composition/H3Palette.h"
#include "../../composition/HeroInfoSkillIcons.h"
#include "../../composition/InterfaceKeying.h"
#include "../../composition/SpellIntComposer.h"
#include "../../composition/UnSpecialtyComposer.h"
#include "../../imaging/HighResMask.h"
#include "../../imaging/ImageDenoiser.h"
#include "../../imaging/ImageQuantizer.h"
#include "../../resources/AdventureDirectionOverrides.h"
#include "../../resources/AnimationFrameMapping.h"
#include "../../../../client/filters/xBRZ/xbrz.h"
#include "../../../../lib/VCMIDirs.h"

#pragma push_macro("emit")
#undef emit
#include "../../../../lib/CCreatureHandler.h"
#include "../../../../lib/GameLibrary.h"
#pragma pop_macro("emit")

#include "../../../../lib/ScopeGuard.h"
#include "../../../../lib/constants/EntityIdentifiers.h"
#include "../../../../lib/filesystem/Filesystem.h"
#include "../../../../lib/json/JsonNode.h"
#include "../../../../lib/logging/CLogger.h"
#include "../../../../lib/mapping/MapFeaturesH3M.h"
#include "../../../../lib/mapping/MapFormat.h"
#include "../../../../lib/modding/ModScope.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QImageWriter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QPainter>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUuid>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <future>
#include <limits>
#include <numeric>
#include <queue>
#include <thread>

#if defined(_WIN32)
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	include <windows.h>
#elif defined(__linux__)
#	include <sys/sysinfo.h>
#elif defined(__APPLE__)
#	include <sys/sysctl.h>
#endif

#include <QThread>
