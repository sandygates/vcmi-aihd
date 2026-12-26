/*
 * ManifestRunner.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "ManifestRunner.h"

#include "DefCodec.h"
#include "ImageCodec.h"
#include "ImageMemoryCache.h"
#include "ImageRefineBackend.h"
#include "json.hpp"
#include "LodArchive.h"
#include "Manifest.h"
#include "ManifestCodec.h"
#include "MappingProcessor.h"
#include "MvpStages.h"
#include "PathUtils.h"
#include "RealEsrganBackend.h"
#include "RealEsrganProcess.h"
#include "SeedVr2Backend.h"
#include "SpecializedMapping.h"
#include "TerrainTileUpscaler.h"
#include "ZipWriter.h"

#include "highresgen/pipeline/PipelineRegistry.h"

#if defined(HIGHRES_REALESRGAN_HAS_GFPGAN)
#include "generation/inference/GFPGANFaceRestorer.h"
#endif

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cwctype>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace
{
using namespace HighResPipeline;
using HighResMvp::GenerationEvent;
using HighResMvp::GenerationEventKind;
using HighResMvp::GenerationEventSink;
using HighResMvp::CategoryAlgorithm;
using HighResMvp::QuantizationMode;
using HighResMvp::ReconstructMethod;
using HighResMvp::UnsupportedPolicy;
using HighResMvp::UpscaleMethod;
using HighResMvp::pathToUtf8;

std::atomic<CancellationToken *> manifestCancellation = nullptr;

BOOL WINAPI manifestControlHandler(DWORD controlType)
{
	if(controlType != CTRL_C_EVENT && controlType != CTRL_BREAK_EVENT)
		return FALSE;
	CancellationToken * cancellation =
		manifestCancellation.load(std::memory_order_acquire);
	if(cancellation == nullptr)
		return FALSE;
	cancellation->cancel();
	return TRUE;
}

class ManifestCancellationScope
{
public:
	explicit ManifestCancellationScope(CancellationToken & cancellation)
	{
		manifestCancellation.store(&cancellation, std::memory_order_release);
		if(!SetConsoleCtrlHandler(manifestControlHandler, TRUE))
		{
			manifestCancellation.store(nullptr, std::memory_order_release);
			throw std::runtime_error("Failed to install the cancellation handler.");
		}
	}

	~ManifestCancellationScope()
	{
		SetConsoleCtrlHandler(manifestControlHandler, FALSE);
		manifestCancellation.store(nullptr, std::memory_order_release);
	}
};

class ManifestProgressSink final : public ProgressSink
{
public:
	explicit ManifestProgressSink(GenerationEventSink & events)
		: events(events)
	{}

	void report(const ProgressEvent & event) override
	{
		events.report(GenerationEvent{
			GenerationEventKind::PROGRESS,
			event.stage,
			event.assetId,
			{},
			event.completed,
			event.total,
		});
	}

private:
	GenerationEventSink & events;
};

class ConsoleGenerationEventSink final : public GenerationEventSink
{
public:
	void report(const GenerationEvent & event) override
	{
		switch(event.kind)
		{
		case GenerationEventKind::PROGRESS:
			std::cout
				<< '[' << event.stage << "] "
				<< event.assetId << ' '
				<< event.completed << '/' << event.total;
			if(event.estimatedRemainingMs)
				std::cout << " remaining=" << *event.estimatedRemainingMs << "ms";
			std::cout << '\n';
			break;
		case GenerationEventKind::LOG:
			std::cout << event.message << '\n';
			break;
		case GenerationEventKind::WARNING:
			std::cerr << "Warning: " << event.message << '\n';
			break;
		case GenerationEventKind::ERROR_MESSAGE:
			std::cerr << "Error: " << event.message << '\n';
			break;
		case GenerationEventKind::RESOURCE_GENERATED:
			break;
		case GenerationEventKind::SKIPPED:
			std::cout
				<< "Skipped " << event.assetId
				<< ": " << event.message << '\n';
			break;
		case GenerationEventKind::PACK_GENERATED:
			std::cout << "Packed " << event.outputPath << '\n';
			break;
		case GenerationEventKind::METRICS:
			break;
		}
	}
};

std::wstring lowerWide(std::wstring value)
{
	for(wchar_t & character : value)
		character = static_cast<wchar_t>(std::towlower(character));
	return value;
}

std::string lowerAscii(std::string value)
{
	for(char & character : value)
	{
		character = static_cast<char>(
			std::tolower(static_cast<unsigned char>(character))
		);
	}
	return value;
}

bool isOreMineSpriteResource(const std::string & resourcePath)
{
	const std::string lowered = lowerAscii(resourcePath);
	size_t start = 0;
	while(start < lowered.size())
	{
		size_t end = lowered.find_first_of("/\\", start);
		if(end == std::string::npos)
			end = lowered.size();
		const std::string component = lowered.substr(start, end - start);
		const std::string stem = component.substr(0, component.find('.'));
		if(stem.rfind("avmor", 0) == 0)
			return true;
		if(end == lowered.size())
			break;
		start = end + 1;
	}
	return false;
}

bool isTownBuildingResource(const std::string & resourcePath)
{
	const std::string lowered = lowerAscii(resourcePath);
	size_t start = 0;
	while(start < lowered.size())
	{
		size_t end = lowered.find_first_of("/\\", start);
		if(end == std::string::npos)
			end = lowered.size();
		const std::string component = lowered.substr(start, end - start);
		const std::string stem = component.substr(0, component.find('.'));
		if(stem.size() >= 4 && stem.rfind("tb", 0) == 0)
			return true;
		if(end == lowered.size())
			break;
		start = end + 1;
	}
	return false;
}

bool supportedImage(const std::filesystem::path & path)
{
	static const std::set<std::wstring> extensions{
		L".png",
		L".jpg",
		L".jpeg",
		L".bmp",
		L".tga",
		L".pcx",
	};
	return extensions.contains(lowerWide(path.extension().wstring()));
}

int64_t fileBytes(const std::filesystem::path & path)
{
	std::error_code error;
	const uintmax_t size = std::filesystem::file_size(path, error);
	return error ? -1 : static_cast<int64_t>(size);
}

bool supportedAnimation(const std::filesystem::path & path)
{
	return lowerWide(path.extension().wstring()) == L".def";
}

std::string jsonEscape(const std::string & value)
{
	std::string result;
	result.reserve(value.size());
	for(const char character : value)
	{
		switch(character)
		{
		case '\\':
		case '"':
			result.push_back('\\');
			result.push_back(character);
			break;
		case '\n':
			result += "\\n";
			break;
		case '\r':
			result += "\\r";
			break;
		case '\t':
			result += "\\t";
			break;
		default:
			result.push_back(character);
			break;
		}
	}
	return result;
}

bool isSubmodArchivePath(const std::string & value)
{
	const std::filesystem::path path = HighResMvp::pathFromUtf8(value);
	std::vector<std::wstring> parts;
	for(const std::filesystem::path & part : path)
		parts.push_back(part.wstring());
	return parts.size() >= 3
		&& lowerWide(parts[0]) == L"mods"
		&& lowerWide(parts.back()) == L"content.zip";
}

void writeSubmodModJson(
	const std::filesystem::path & outputDirectory,
	const std::filesystem::path & packPath,
	const HighResMvp::ManifestCategory & category,
	const HighResMvp::ManifestMod & mod
)
{
	const std::filesystem::path relative =
		packPath.lexically_relative(outputDirectory);
	std::vector<std::filesystem::path> parts;
	for(const std::filesystem::path & part : relative)
		parts.push_back(part);
	if(parts.size() < 3
		|| parts.size() % 2 == 0
		|| lowerWide(parts.back().wstring()) != L"content.zip")
	{
		throw std::runtime_error(
			"Invalid generated submod archive path: "
			+ pathToUtf8(packPath)
		);
	}

	std::vector<std::filesystem::path> modDirectories;
	std::filesystem::path current = outputDirectory;
	for(size_t index = 0; index + 1 < parts.size(); index += 2)
	{
		if(lowerWide(parts[index].wstring()) != L"mods"
			|| lowerWide(parts[index + 1].wstring()) == L"mods"
			|| lowerWide(parts[index + 1].wstring()) == L"content.zip")
		{
			throw std::runtime_error(
				"Invalid generated submod hierarchy: "
				+ pathToUtf8(packPath)
			);
		}
		current /= parts[index];
		current /= parts[index + 1];
		modDirectories.push_back(current);
	}
	if(modDirectories.empty())
	{
		throw std::runtime_error(
			"Generated submod archive has no mod directory: "
			+ pathToUtf8(packPath)
		);
	}

	const auto stringOr = [](const std::string & value, const std::string & fallback)
	{
		return value.empty() ? fallback : value;
	};
	for(size_t index = 0; index < modDirectories.size(); ++index)
	{
		const std::filesystem::path & directory = modDirectories[index];
		const std::string modName = HighResMvp::wideToUtf8(
			directory.filename().wstring()
		);
		const bool leaf = index + 1 == modDirectories.size();
		const std::string description = leaf
			? "Generated high-resolution resources for category "
				+ category.id + "."
			: "Generated high-resolution resource category.";

		std::filesystem::create_directories(directory);
		const std::filesystem::path path = directory / "mod.json";
		std::ofstream file(path, std::ios::binary | std::ios::trunc);
		if(!file)
			throw std::runtime_error("Failed to write submod mod.json.");

		file
			<< "{\n"
			<< "  \"modType\": \"Graphical\",\n"
			<< "  \"name\": \"" << jsonEscape(modName) << "\",\n"
			<< "  \"description\": \"" << jsonEscape(description) << "\",\n"
			<< "  \"author\": \"" << jsonEscape(stringOr(mod.author, "VCMI")) << "\",\n"
			<< "  \"version\": \"" << jsonEscape(stringOr(mod.version, "1.0")) << "\",\n"
			<< "  \"contact\": \"" << jsonEscape(stringOr(mod.contact, "https://vcmi.eu")) << "\"\n"
			<< "}\n";
	}
}

std::string globToRegex(const std::string & pattern)
{
	if(pattern.empty())
		throw std::invalid_argument("Glob pattern must not be empty.");

	std::string result = "^";
	for(size_t index = 0; index < pattern.size(); ++index)
	{
		const char character = pattern[index];
		if(character == '*')
		{
			if(index + 1 < pattern.size() && pattern[index + 1] == '*')
			{
				++index;
				if(index + 1 < pattern.size() && pattern[index + 1] == '/')
				{
					++index;
					result += "(?:.*/)?";
				}
				else
				{
					result += ".*";
				}
			}
			else
			{
				result += "[^/]*";
			}
		}
		else if(character == '?')
		{
			result += "[^/]";
		}
		else
		{
			if(std::string_view(".^$|()[]{}+\\").find(character) != std::string_view::npos)
				result.push_back('\\');
			result.push_back(character);
		}
	}
	result += '$';
	return result;
}

bool globMatches(const std::string & value, const std::string & pattern)
{
	try
	{
		const std::regex expression(
			globToRegex(pattern),
			std::regex::ECMAScript | std::regex::icase
		);
		return std::regex_match(value, expression);
	}
	catch(const std::regex_error & exception)
	{
		throw std::invalid_argument(
			"Invalid glob pattern '" + pattern + "': " + exception.what()
		);
	}
}

bool matchesAny(
	const std::string & value,
	const std::vector<std::string> & patterns
)
{
	return std::any_of(
		patterns.begin(),
		patterns.end(),
		[&](const std::string & pattern)
		{
			return globMatches(value, pattern);
		}
	);
}

bool safeRelativePath(const std::filesystem::path & path)
{
	if(path.empty() || path.is_absolute() || path.has_root_name() || path.has_root_directory())
		return false;
	for(const std::filesystem::path & part : path)
	{
		if(part.empty() || part == L"." || part == L"..")
			return false;
	}
	return true;
}

std::filesystem::path checkedRelativeOutput(const std::string & value)
{
	const std::filesystem::path path = HighResMvp::pathFromUtf8(value);
	if(!safeRelativePath(path))
		throw std::invalid_argument("Output path must be a safe relative path: " + value);
	return path;
}

std::string replaceScaleToken(std::string value, int scale)
{
	const std::string token = "{scale}";
	size_t position = 0;
	while((position = value.find(token, position)) != std::string::npos)
	{
		value.replace(position, token.size(), std::to_string(scale));
		position += 1;
	}
	return value;
}

bool containsScaleToken(const std::string & value)
{
	return value.find("{scale}") != std::string::npos;
}

std::filesystem::path imageOutputPath(
	const std::filesystem::path & resourcePath,
	int scale
)
{
	std::filesystem::path relative = resourcePath;
	relative.replace_extension();
	const std::wstring generic = relative.generic_wstring();
	const std::wstring lowered = lowerWide(generic);
	if(lowered.starts_with(L"data/"))
		return std::filesystem::path(L"DATA" + std::to_wstring(scale) + L"X")
			/ generic.substr(5);
	if(lowered.starts_with(L"sprites/"))
		return std::filesystem::path(L"SPRITES" + std::to_wstring(scale) + L"X")
			/ generic.substr(8);
	return std::filesystem::path(L"DATA" + std::to_wstring(scale) + L"X")
		/ L"GENERIC"
		/ generic;
}

std::filesystem::path imageOutputFile(
	const std::filesystem::path & resourcePath,
	int scale
)
{
	std::filesystem::path result = imageOutputPath(resourcePath, scale);
	result += L".PNG";
	return result;
}

std::filesystem::path animationResourceBase(const std::filesystem::path & resourcePath)
{
	std::filesystem::path result = resourcePath;
	result.replace_extension();
	const std::wstring generic = result.generic_wstring();
	const std::wstring lowered = lowerWide(generic);
	if(lowered.starts_with(L"sprites/"))
		result = generic.substr(8);
	return result;
}

std::string normalizedOutputPath(const std::filesystem::path & path)
{
	return lowerAscii(pathToUtf8(path.lexically_normal()));
}

HighResMvp::ZipArchiveEntries::const_iterator findArchiveEntry(
	const HighResMvp::ZipArchiveEntries & archive,
	const std::filesystem::path & stageDirectory,
	const std::filesystem::path & path
)
{
	if(archive.empty() || stageDirectory.empty())
		return archive.end();

	std::error_code error;
	const std::filesystem::path relative =
		std::filesystem::relative(path, stageDirectory, error)
			.lexically_normal();
	if(error || relative.empty() || relative.native().starts_with(L".."))
		return archive.end();

	const std::string relativePath = pathToUtf8(relative);
	const auto exact = archive.find(relativePath);
	if(exact != archive.end())
		return exact;

	const std::string normalized = lowerAscii(relativePath);
	return std::find_if(
		archive.begin(),
		archive.end(),
		[&normalized](const auto & item)
		{
			return lowerAscii(item.first) == normalized;
		}
	);
}

std::filesystem::path animationScaleRoot(int scale)
{
	return std::filesystem::path(
		L"SPRITES" + std::to_wstring(scale) + L"X"
	);
}

std::wstring animationFrameName(size_t group, size_t frame)
{
	wchar_t buffer[32]{};
	swprintf_s(buffer, L"%03zu_%05zu.PNG", group, frame);
	return buffer;
}

std::filesystem::path refineMarkerPath(const std::filesystem::path & output)
{
	return std::filesystem::path(output.wstring() + L".refine");
}

bool hasRefineMarker(const std::filesystem::path & output)
{
	std::error_code ec;
	return std::filesystem::is_regular_file(refineMarkerPath(output), ec) && !ec;
}

bool writeRefineMarker(
	const std::filesystem::path & output,
	const HighResMvp::ManifestRefine & refine,
	std::string & error
)
{
	const std::filesystem::path marker = refineMarkerPath(output);
	std::error_code ec;
	if(!marker.parent_path().empty())
		std::filesystem::create_directories(marker.parent_path(), ec);
	if(ec)
	{
		error = "Failed to create directory for refine marker "
			+ HighResMvp::pathToUtf8(marker) + ": " + ec.message();
		return false;
	}

	discord::json::Value payload;
	payload.set_object();
	payload.obj()["prompt"].set_string(refine.prompt);
	payload.obj()["model"].set_string(
		refine.model.empty() ? std::string("flux2-klein-4b") : refine.model
	);
	payload.obj()["seed"].set_number(
		static_cast<double>(refine.seed.value_or(42))
	);
	payload.obj()["steps"].set_number(
		static_cast<double>(refine.steps.value_or(4))
	);
	payload.obj()["cfg"].set_number(refine.cfg.value_or(1.0));
	payload.obj()["resolution"].set_number(
		static_cast<double>(refine.resolution.value_or(640))
	);
	if(refine.tiled.value_or(false))
		payload.obj()["tiled"].set_bool(true);
	if(refine.tileOverlap.has_value())
		payload.obj()["tileOverlap"].set_number(static_cast<double>(*refine.tileOverlap));
	if(refine.contextPadding.has_value())
		payload.obj()["contextPadding"].set_number(static_cast<double>(*refine.contextPadding));
	if(refine.feather.has_value())
		payload.obj()["feather"].set_number(static_cast<double>(*refine.feather));
	if(refine.matting.value_or(false))
		payload.obj()["matting"].set_bool(true);
	if(refine.preserveColor.value_or(false))
		payload.obj()["preserveColor"].set_bool(true);
	if(!refine.referenceImage.empty())
		payload.obj()["referenceImage"].set_string(refine.referenceImage);
	if(!refine.contours.empty())
	{
		discord::json::Value contours;
		contours.set_array();
		for(const HighResMvp::ManifestRefineContour & contour : refine.contours)
		{
			if(contour.points.size() < 3)
				continue;
			discord::json::Value item;
			item.set_object();
			item.obj()["include"].set_bool(contour.include);
			discord::json::Value pts;
			pts.set_array();
			for(const HighResMvp::ManifestRefineContourPoint & pt : contour.points)
			{
				discord::json::Value pair;
				pair.set_array();
				discord::json::Value xv;
				xv.set_number(pt.x);
				discord::json::Value yv;
				yv.set_number(pt.y);
				pair.arr().push_back(std::move(xv));
				pair.arr().push_back(std::move(yv));
				pts.arr().push_back(std::move(pair));
			}
			item.obj()["points"] = std::move(pts);
			contours.arr().push_back(std::move(item));
		}
		if(!contours.arr().empty())
			payload.obj()["contours"] = std::move(contours);
	}
	const std::filesystem::path tempPath(marker.wstring() + L".tmp");
	{
		std::ofstream out(tempPath, std::ios::binary | std::ios::trunc);
		if(!out)
		{
			error = "Failed to open refine marker for writing: "
				+ HighResMvp::pathToUtf8(marker);
			return false;
		}
		const std::string encoded = discord::json::stringify(payload);
		out.write(encoded.data(), static_cast<std::streamsize>(encoded.size()));
		out.flush();
		if(!out)
		{
			error = "Failed to write refine marker: "
				+ HighResMvp::pathToUtf8(marker);
			return false;
		}
	}
	std::filesystem::rename(tempPath, marker, ec);
	if(ec)
	{
		std::filesystem::remove(marker, ec);
		ec.clear();
		std::filesystem::rename(tempPath, marker, ec);
		if(ec)
		{
			error = "Failed to commit refine marker "
				+ HighResMvp::pathToUtf8(marker) + ": " + ec.message();
			std::error_code cleanupError;
			std::filesystem::remove(tempPath, cleanupError);
			return false;
		}
	}
	return true;
}

void removeRefineMarker(const std::filesystem::path & output)
{
	std::error_code ec;
	std::filesystem::remove(refineMarkerPath(output), ec);
}

bool outputFileMatchesDimensions(
	const std::filesystem::path & output,
	uint32_t width,
	uint32_t height
)
{
	if(!std::filesystem::is_regular_file(output))
		return false;

	HighResMvp::DecodedImage existing;
	std::string error;
	return HighResMvp::decodeImage(output, existing, error)
		&& existing.width == width
		&& existing.height == height;
}

bool outputComplete(
	const std::filesystem::path & output,
	int scale,
	const std::filesystem::path & input
)
{
	if(hasRefineMarker(output))
		return false;
	if(!std::filesystem::is_regular_file(output))
		return false;
	HighResMvp::DecodedImage source;
	HighResMvp::DecodedImage existing;
	std::string error;
	if(!HighResMvp::decodeImage(input, source, error)
		|| !HighResMvp::decodeImage(output, existing, error))
	{
		return false;
	}
	return existing.width == source.width * static_cast<uint32_t>(scale)
		&& existing.height == source.height * static_cast<uint32_t>(scale);
}

bool outputComplete(
	const std::filesystem::path & output,
	int scale,
	uint32_t sourceWidth,
	uint32_t sourceHeight
)
{
	if(hasRefineMarker(output))
		return false;
	return outputFileMatchesDimensions(
		output,
		sourceWidth * static_cast<uint32_t>(scale),
		sourceHeight * static_cast<uint32_t>(scale)
	);
}

bool outputCompleteAtSize(
	const std::filesystem::path & output,
	uint32_t width,
	uint32_t height
)
{
	if(hasRefineMarker(output))
		return false;
	return outputFileMatchesDimensions(output, width, height);
}

const std::vector<unsigned char> * archiveEntryAt(
	const HighResMvp::ZipArchiveEntries & archive,
	const std::filesystem::path & stageDirectory,
	const std::filesystem::path & path
)
{
	if(archive.empty() || stageDirectory.empty())
		return nullptr;

	const auto entry = findArchiveEntry(archive, stageDirectory, path);
	if(entry == archive.end())
		return nullptr;
	return &entry->second;
}

bool hasRefineMarker(
	const std::filesystem::path & output,
	const std::filesystem::path & stageDirectory,
	const HighResMvp::ZipArchiveEntries & archive
)
{
	if(hasRefineMarker(output))
		return true;
	return archiveEntryAt(archive, stageDirectory, refineMarkerPath(output)) != nullptr;
}

bool outputFileOrArchiveMatchesDimensions(
	const std::filesystem::path & output,
	const std::filesystem::path & stageDirectory,
	const HighResMvp::ZipArchiveEntries & archive,
	uint32_t width,
	uint32_t height
)
{
	if(outputFileMatchesDimensions(output, width, height))
		return true;

	const auto archived = archiveEntryAt(archive, stageDirectory, output);
	if(!archived)
		return false;

	HighResMvp::DecodedImage existing;
	std::string error;
	return HighResMvp::decodeImageFromMemory(*archived, existing, error)
		&& existing.width == width
		&& existing.height == height;
}

bool outputCompleteAtSize(
	const std::filesystem::path & output,
	const std::filesystem::path & stageDirectory,
	const HighResMvp::ZipArchiveEntries & archive,
	uint32_t width,
	uint32_t height
)
{
	if(hasRefineMarker(output, stageDirectory, archive))
		return false;
	return outputFileOrArchiveMatchesDimensions(
		output,
		stageDirectory,
		archive,
		width,
		height
	);
}

bool outputComplete(
	const std::filesystem::path & output,
	const std::filesystem::path & stageDirectory,
	const HighResMvp::ZipArchiveEntries & archive,
	int scale,
	uint32_t sourceWidth,
	uint32_t sourceHeight
)
{
	return outputCompleteAtSize(
		output,
		stageDirectory,
		archive,
		sourceWidth * static_cast<uint32_t>(scale),
		sourceHeight * static_cast<uint32_t>(scale)
	);
}

bool packagedFileMatches(
	const std::filesystem::path & output,
	std::string_view expected,
	const std::filesystem::path & stageDirectory,
	const HighResMvp::ZipArchiveEntries & archive
)
{
	const auto matches = [expected](const std::vector<unsigned char> & bytes)
	{
		return bytes.size() == expected.size()
			&& std::equal(
				bytes.begin(),
				bytes.end(),
				expected.begin(),
				[](unsigned char actual, char expectedCharacter)
				{
					return actual == static_cast<unsigned char>(expectedCharacter);
				}
			);
	};

	if(std::filesystem::is_regular_file(output))
	{
		std::ifstream input(output, std::ios::binary);
		const std::vector<unsigned char> bytes{
			std::istreambuf_iterator<char>(input),
			std::istreambuf_iterator<char>(),
		};
		if(!input.eof() && !input.good())
			return false;
		return matches(bytes);
	}

	const auto archived = archiveEntryAt(archive, stageDirectory, output);
	return archived != nullptr && matches(*archived);
}

std::vector<std::filesystem::path> collectStagedFiles(
	const std::filesystem::path & stageDirectory
)
{
	std::vector<std::filesystem::path> files;
	std::error_code ec;
	if(stageDirectory.empty() || !std::filesystem::is_directory(stageDirectory, ec))
		return files;
	for(std::filesystem::recursive_directory_iterator it(
			stageDirectory,
			std::filesystem::directory_options::skip_permission_denied,
			ec
		),
		end;
		!ec && it != end;
		it.increment(ec))
	{
		std::error_code entryError;
		if(!it->is_regular_file(entryError) || entryError)
			continue;
		const std::wstring filename = lowerWide(it->path().filename().wstring());
		if(filename.ends_with(L".tmp"))
			continue;
		files.push_back(it->path());
	}
	std::sort(files.begin(), files.end());
	return files;
}

bool stageOutputsDifferFromArchive(
	const std::filesystem::path & stageDirectory,
	const HighResMvp::ZipArchiveEntries & archive,
	const std::set<std::string> & expectedOutputs
)
{
	if(stageDirectory.empty() || archive.empty())
		return false;

	std::set<std::filesystem::path> candidateOutputs;
	for(const std::string & expected : expectedOutputs)
		candidateOutputs.insert(HighResMvp::pathFromUtf8(expected));
	for(const std::filesystem::path & staged : collectStagedFiles(stageDirectory))
		candidateOutputs.insert(staged);

	for(const std::filesystem::path & output : candidateOutputs)
	{
		if(!std::filesystem::is_regular_file(output))
			continue;
		std::error_code sizeError;
		const uintmax_t outputSize =
			std::filesystem::file_size(output, sizeError);
		if(sizeError || outputSize == static_cast<uintmax_t>(-1))
			return true;

		const std::vector<unsigned char> * archived =
			archiveEntryAt(archive, stageDirectory, output);
		if(archived == nullptr || archived->size() != outputSize)
			return true;

		std::ifstream input(output, std::ios::binary);
		if(!input)
			return true;
		const std::vector<unsigned char> bytes{
			std::istreambuf_iterator<char>(input),
			std::istreambuf_iterator<char>(),
		};
		if(!input.eof() && !input.good())
			return true;
		if(bytes != *archived)
			return true;
	}
	return false;
}

std::string animationBasepath(const std::filesystem::path & basepath)
{
	std::string result = pathToUtf8(basepath);
	if(!result.empty() && !result.ends_with('/'))
		result.push_back('/');
	return result;
}

std::string animationLayoutContent(
	const std::filesystem::path & path,
	const std::filesystem::path & basepath,
	const std::filesystem::path & defFile,
	const std::map<size_t, std::vector<std::filesystem::path>> & frameFiles
)
{
	std::ostringstream output;
	output
		<< "{\n  \"basepath\": \""
		<< jsonEscape(animationBasepath(basepath))
		<< "\",\n  \"sequences\": [";
	bool firstSequence = true;
	for(const auto & [group, frames] : frameFiles)
	{
		if(!firstSequence)
			output << ',';
		firstSequence = false;
		output << "\n    {\"group\": " << group << ", \"frames\": []}";
	}
	output << "\n  ],\n  \"images\": [";

	bool firstImage = true;
	for(const auto & [group, frames] : frameFiles)
	{
		for(size_t frame = 0; frame < frames.size(); ++frame)
		{
			if(!firstImage)
				output << ',';
			firstImage = false;
			const std::filesystem::path relative =
				std::filesystem::relative(frames[frame], path.parent_path());
			output
				<< "\n    {\"group\": " << group
				<< ", \"frame\": " << frame
				<< ", \"file\": \""
				<< jsonEscape(pathToUtf8(relative)) << "\""
				<< ", \"defFile\": \""
				<< jsonEscape(pathToUtf8(defFile)) << "\""
				<< ", \"defGroup\": " << group
				<< ", \"defFrame\": " << frame
				<< '}';
		}
	}
	output << "\n  ]\n}\n";
	return output.str();
}

std::string sparseAnimationLayoutContent(
	const std::filesystem::path & path,
	const std::filesystem::path & basepath,
	const std::filesystem::path & defFile,
	const std::map<size_t, std::map<size_t, std::filesystem::path>> & frameFiles
)
{
	std::ostringstream output;
	output
		<< "{\n  \"basepath\": \""
		<< jsonEscape(animationBasepath(basepath))
		<< "\",\n  \"sequences\": [";
	bool firstSequence = true;
	for(const auto & [group, frames] : frameFiles)
	{
		if(!firstSequence)
			output << ',';
		firstSequence = false;
		output << "\n    {\"group\": " << group << ", \"frames\": []}";
	}
	output << "\n  ],\n  \"images\": [";

	bool firstImage = true;
	for(const auto & [group, frames] : frameFiles)
	{
		for(const auto & [frame, file] : frames)
		{
			if(!firstImage)
				output << ',';
			firstImage = false;
			const std::filesystem::path relative =
				std::filesystem::relative(file, path.parent_path());
			output
				<< "\n    {\"group\": " << group
				<< ", \"frame\": " << frame
				<< ", \"file\": \""
				<< jsonEscape(pathToUtf8(relative)) << "\""
				<< ", \"defFile\": \""
				<< jsonEscape(pathToUtf8(defFile)) << "\""
				<< ", \"defGroup\": " << group
				<< ", \"defFrame\": " << frame
				<< '}';
		}
	}
	output << "\n  ]\n}\n";
	return output.str();
}

void writeTextFile(const std::filesystem::path & path, std::string_view content)
{
	std::filesystem::create_directories(path.parent_path());
	std::ofstream output(path, std::ios::binary | std::ios::trunc);
	if(!output)
		throw std::runtime_error("Failed to write " + pathToUtf8(path) + ".");
	output.write(content.data(), static_cast<std::streamsize>(content.size()));
	if(!output)
		throw std::runtime_error("Failed to write " + pathToUtf8(path) + ".");
}

void writeModJson(
	const std::filesystem::path & outputDirectory,
	const HighResMvp::ManifestMod & mod,
	const std::vector<HighResMvp::ManifestCategory> & categories,
	const std::string & contentDirectory
)
{
	std::filesystem::create_directories(outputDirectory);
	std::ofstream file(outputDirectory / "mod.json", std::ios::binary | std::ios::trunc);
	if(!file)
		throw std::runtime_error("Failed to write mod.json.");

	const auto stringOr = [](const std::string & value, const std::string & fallback)
	{
		return value.empty() ? fallback : value;
	};
	file
		<< "{\n"
		<< "  \"modType\": \"Graphical\",\n"
		<< "  \"name\": \"" << jsonEscape(stringOr(mod.name, "ai-hd")) << "\",\n"
		<< "  \"description\": \"" << jsonEscape(stringOr(mod.description, "Generated high-resolution graphics.")) << "\",\n"
		<< "  \"author\": \"" << jsonEscape(stringOr(mod.author, "VCMI")) << "\",\n"
		<< "  \"version\": \"" << jsonEscape(stringOr(mod.version, "1.0")) << "\",\n"
		<< "  \"contact\": \"" << jsonEscape(stringOr(mod.contact, "https://vcmi.eu")) << "\"";
	const auto archivePath = [](const std::string & path)
	{
		return path.starts_with('/') ? path : "/" + path;
	};
	std::vector<std::string> archives;
	for(const HighResMvp::ManifestCategory & category : categories)
	{
		if(!category.pack || isSubmodArchivePath(category.pack->path))
			continue;
		if(!std::filesystem::is_regular_file(
			outputDirectory / HighResMvp::pathFromUtf8(category.pack->path)
		))
		{
			continue;
		}
		archives.push_back(category.pack->path);
	}
	if(!archives.empty())
	{
		file
			<< ",\n"
			<< "  \"filesystem\": {\n"
			<< "    \"\": [\n"
			<< "      {\"type\": \"dir\", \"path\": \""
			<< jsonEscape(archivePath(stringOr(contentDirectory, "content")))
			<< "\"}";
		for(const std::string & archive : archives)
		{
			file
				<< ",\n"
				<< "      {\"type\": \"zip\", \"path\": \""
				<< jsonEscape(archivePath(archive))
				<< "\"}";
		}
		file
			<< "\n    ]\n"
			<< "  }";
	}
	file << "\n}\n";
}

bool supportsScale(const std::vector<int> & scales, int scale)
{
	return scales.empty() || std::binary_search(scales.begin(), scales.end(), scale);
}

const std::vector<int> & outputScales(
	const HighResMvp::Manifest & manifest,
	const HighResMvp::ManifestInput & input
)
{
	return input.scales.empty() ? manifest.generation.scales : input.scales;
}

struct SourceArchiveCache
{
	std::mutex mutex;
	std::filesystem::path archive;
	HighResMvp::ZipArchiveEntries entries;
	std::atomic<int64_t> cachedFileCount{0};
	std::atomic<int64_t> cachedBytes{0};
};

struct ResolvedAsset
{
	const HighResMvp::ManifestCategory * category = nullptr;
	const HighResMvp::ManifestInput * definition = nullptr;
	std::string runtimeId;
	std::filesystem::path source;
	std::filesystem::path resourcePath;
	HighResMvp::ManifestInputType type = HighResMvp::ManifestInputType::AUTO;
	std::shared_ptr<SourceArchiveCache> archiveCache;
	mutable std::shared_ptr<const std::vector<unsigned char>> sourceBytes;
	bool animationBatch = false;
};

struct DiscoveredCategory
{
	const HighResMvp::ManifestCategory * category = nullptr;
	std::vector<ResolvedAsset> assets;
};

struct CategoryOutputContext
{
	std::filesystem::path stageDirectory;
	std::filesystem::path contentRoot;
	std::filesystem::path packPath;
	HighResMvp::ZipArchiveEntries archiveEntries;
	HighResMvp::ZipArchiveTimestamps archiveTimestamps;
};

using FrameReference = std::pair<size_t, size_t>;

std::vector<FrameReference> animationFrameOrder(
	const HighResMvp::DefAnimation & animation
)
{
	std::vector<FrameReference> result;
	for(const auto & [group, frames] : animation.groups)
	{
		for(size_t frame = 0; frame < frames.size(); ++frame)
			result.emplace_back(group, frame);
	}
	return result;
}

bool ensureAssetBytes(const ResolvedAsset & asset, std::string & error)
{
	if(asset.sourceBytes || !asset.definition->source.entry
		|| !std::filesystem::is_regular_file(asset.source))
		return true;

	std::vector<unsigned char> bytes;
	const std::string extension = lowerAscii(pathToUtf8(asset.source.extension()));
	if(extension == ".lod" || extension == ".pac")
	{
		if(!HighResMvp::readLodEntry(
			asset.source,
			*asset.definition->source.entry,
			bytes,
			error))
			return false;
	}
	else if(extension == ".zip")
	{
		if(!asset.archiveCache)
		{
			error = "ZIP source archive cache is unavailable.";
			return false;
		}

		std::lock_guard lock(asset.archiveCache->mutex);
		if(asset.archiveCache->archive != asset.source)
		{
			HighResMvp::ZipArchiveEntries entries;
			if(!HighResMvp::readZipArchive(asset.source, entries, error))
			{
				error = "Failed to read ZIP source archive '"
					+ pathToUtf8(asset.source) + "': " + error;
				return false;
			}
			int64_t archiveBytes = 0;
			for(const auto & [entryPath, entryData] : entries)
			{
				(void)entryPath;
				archiveBytes += static_cast<int64_t>(entryData.size());
			}
			const int64_t archiveFiles = static_cast<int64_t>(entries.size());
			asset.archiveCache->entries = std::move(entries);
			asset.archiveCache->archive = asset.source;
			asset.archiveCache->cachedFileCount.store(archiveFiles, std::memory_order_relaxed);
			asset.archiveCache->cachedBytes.store(archiveBytes, std::memory_order_relaxed);
		}

		const std::string entry = pathToUtf8(
			HighResMvp::pathFromUtf8(*asset.definition->source.entry)
				.lexically_normal()
		);
		const auto found = asset.archiveCache->entries.find(entry);
		if(found == asset.archiveCache->entries.end())
		{
			error = "ZIP entry was not found: " + entry;
			return false;
		}
		bytes = found->second;
	}
	else
	{
		error = "Only LOD, PAC, and ZIP archives support entry lookup: "
			+ pathToUtf8(asset.source);
		return false;
	}
	asset.sourceBytes = std::make_shared<const std::vector<unsigned char>>(
		std::move(bytes)
	);
	return true;
}

bool decodeAssetImage(
	const ResolvedAsset & asset,
	HighResMvp::DecodedImage & image,
	std::string & error,
	HighResMvp::ImageDecodeTimings * timings = nullptr
)
{
	if(!ensureAssetBytes(asset, error))
		return false;
	if(asset.sourceBytes)
		return HighResMvp::decodeImageFromMemory(
			*asset.sourceBytes,
			image,
			error,
			timings
		);
	return HighResMvp::decodeImage(asset.source, image, error, timings);
}

bool decodeAssetAnimation(
	const ResolvedAsset & asset,
	HighResMvp::DefAnimation & animation,
	std::string & error
)
{
	if(!ensureAssetBytes(asset, error))
		return false;
	if(asset.sourceBytes)
		return HighResMvp::decodeDefFromMemory(
			*asset.sourceBytes,
			animation,
			error
		);
	return HighResMvp::decodeDefFile(asset.source, animation, error);
}

int64_t assetBytes(const ResolvedAsset & asset)
{
	std::string error;
	(void)ensureAssetBytes(asset, error);
	return asset.sourceBytes
		? static_cast<int64_t>(asset.sourceBytes->size())
		: fileBytes(asset.source);
}

std::string assetSourceKey(const ResolvedAsset & asset)
{
	return asset.sourceBytes
		? "memory:" + asset.runtimeId
		: "file:" + lowerAscii(pathToUtf8(asset.source));
}

bool loadAssetFrame(
	const ResolvedAsset & asset,
	const std::optional<FrameReference> & frame,
	HighResMvp::DecodedImage & image,
	std::string & error
)
{
	if(asset.type == HighResMvp::ManifestInputType::IMAGE)
	{
		if(frame && *frame != FrameReference{0, 0})
		{
			error = "Image source does not support DEF frame selection.";
			return false;
		}
		return decodeAssetImage(asset, image, error);
	}

	HighResMvp::DefAnimation animation;
	if(!decodeAssetAnimation(asset, animation, error))
		return false;
	const FrameReference selected = frame.value_or(FrameReference{0, 0});
	const auto group = animation.groups.find(selected.first);
	if(group == animation.groups.end() || selected.second >= group->second.size())
	{
		error = "Animation source frame is out of range.";
		return false;
	}
	const HighResMvp::DefFrame & source = group->second[selected.second];
	image.width = source.width;
	image.height = source.height;
	image.quantizationBits = 5;
	image.pixels = source.pixels;
	return true;
}

bool mappingTargetIsAnimation(
	const HighResMvp::ManifestMapping & mapping,
	const ResolvedAsset & source
)
{
	if(!mapping.target.kind.empty())
		return mapping.target.kind == "animation";
	if(mapping.target.groupIndex || mapping.target.frameIndex)
		return true;
	return source.type == HighResMvp::ManifestInputType::ANIMATION;
}

std::vector<std::filesystem::path> scanDirectory(
	const std::filesystem::path & directory,
	bool recursive,
	const CancellationToken & cancellation
)
{
	std::vector<std::filesystem::path> result;
	if(recursive)
	{
		for(const std::filesystem::directory_entry & entry :
			std::filesystem::recursive_directory_iterator(directory))
		{
			if(cancellation.isCancelled())
				break;
			if(entry.is_regular_file())
				result.push_back(entry.path());
		}
	}
	else
	{
		for(const std::filesystem::directory_entry & entry :
			std::filesystem::directory_iterator(directory))
		{
			if(cancellation.isCancelled())
				break;
			if(entry.is_regular_file())
				result.push_back(entry.path());
		}
	}
	std::sort(result.begin(), result.end());
	return result;
}

HighResMvp::ManifestInputType inferType(const std::filesystem::path & path)
{
	if(supportedImage(path))
		return HighResMvp::ManifestInputType::IMAGE;
	if(supportedAnimation(path))
		return HighResMvp::ManifestInputType::ANIMATION;
	throw std::invalid_argument(
		"Unsupported input file: " + HighResMvp::wideToUtf8(path.wstring())
	);
}

bool selected(
	const HighResMvp::Manifest & manifest,
	const std::string & category,
	const std::filesystem::path & resourcePath
)
{
	const std::string resource = pathToUtf8(resourcePath);
	if(!manifest.selection.categories.empty())
	{
		const bool categoryMatches = std::any_of(
			manifest.selection.categories.begin(),
			manifest.selection.categories.end(),
			[&](const std::string & value)
			{
				return lowerAscii(value) == lowerAscii(category);
			}
		);
		if(!categoryMatches)
			return false;
	}
	if(!manifest.selection.includeResources.empty()
		&& !matchesAny(resource, manifest.selection.includeResources))
		return false;
	if(matchesAny(resource, manifest.selection.excludeResources))
		return false;
	return true;
}

std::vector<ResolvedAsset> discoverAssets(
	const HighResMvp::Manifest & manifest,
	const HighResMvp::ManifestCategory & category,
	std::set<std::string> & seenSources,
	const std::shared_ptr<SourceArchiveCache> & archiveCache,
	const CancellationToken & cancellation
)
{
	std::vector<ResolvedAsset> result;
	for(const HighResMvp::ManifestInput & input : category.files)
	{
		if(cancellation.isCancelled())
			break;
		if(input.skip)
			continue;

		const std::filesystem::path sourcePath =
			HighResMvp::resolveManifestPath(manifest, input.source.path);

		if(input.source.entry)
		{
			const std::filesystem::path resourcePath =
				HighResMvp::pathFromUtf8(*input.source.entry);
			HighResMvp::ManifestInputType type =
				input.type == HighResMvp::ManifestInputType::AUTO
				? inferType(resourcePath)
				: input.type;
			if(type == HighResMvp::ManifestInputType::IMAGE
				&& !supportedImage(resourcePath))
			{
				throw std::invalid_argument(
					"Input is not a supported image: " + *input.source.entry
				);
			}
			if(type == HighResMvp::ManifestInputType::ANIMATION
				&& !supportedAnimation(resourcePath))
			{
				throw std::invalid_argument(
					"Input is not a DEF animation: " + *input.source.entry
				);
			}

			if(std::filesystem::is_directory(sourcePath))
			{
				const std::filesystem::path file = sourcePath / resourcePath;
				if(!std::filesystem::is_regular_file(file))
					throw std::invalid_argument("Source entry does not exist.");
				const std::string sourceKey = "file:" + lowerAscii(
					pathToUtf8(std::filesystem::weakly_canonical(file))
				);
				if(!seenSources.insert(sourceKey).second)
					continue;
				result.push_back(ResolvedAsset{
					&category,
					&input,
					input.id,
					file,
					resourcePath,
					type,
				});
				result.back().animationBatch = input.animation.value_or(
					type == HighResMvp::ManifestInputType::ANIMATION
				);
				continue;
			}
			if(!std::filesystem::is_regular_file(sourcePath))
				throw std::invalid_argument("Source path does not exist.");
			const std::string extension = lowerAscii(
				pathToUtf8(sourcePath.extension())
			);
			if(extension != ".lod" && extension != ".pac" && extension != ".zip")
			{
				throw std::invalid_argument(
					"Only LOD, PAC, and ZIP archives support entry lookup: "
					+ pathToUtf8(sourcePath)
				);
			}

			const std::string sourceKey = "source:"
				+ lowerAscii(pathToUtf8(std::filesystem::weakly_canonical(sourcePath)))
				+ ":" + lowerAscii(pathToUtf8(resourcePath));
			if(!seenSources.insert(sourceKey).second)
				continue;
			result.push_back(ResolvedAsset{
				&category,
				&input,
				input.id,
				sourcePath,
				resourcePath,
				type,
				extension == ".zip" ? archiveCache : nullptr,
			});
			result.back().animationBatch = input.animation.value_or(
				type == HighResMvp::ManifestInputType::ANIMATION
			);
			continue;
		}

		if(input.mode == HighResMvp::ManifestInputMode::FILE
			|| (input.mode == HighResMvp::ManifestInputMode::AUTO
				&& std::filesystem::is_regular_file(sourcePath)))
		{
			HighResMvp::ManifestInputType type =
				input.type == HighResMvp::ManifestInputType::AUTO
				? inferType(sourcePath)
				: input.type;
			if(type == HighResMvp::ManifestInputType::IMAGE && !supportedImage(sourcePath))
				throw std::invalid_argument("Input is not a supported image.");
			if(type == HighResMvp::ManifestInputType::ANIMATION && !supportedAnimation(sourcePath))
				throw std::invalid_argument("Input is not a DEF animation.");
			const std::string sourceKey = "file:" + lowerAscii(
				pathToUtf8(std::filesystem::weakly_canonical(sourcePath))
			);
			if(!seenSources.insert(sourceKey).second)
				continue;
			result.push_back(ResolvedAsset{
				&category,
				&input,
				input.id,
				sourcePath,
				HighResMvp::pathFromUtf8(input.source.path),
				type,
			});
			result.back().animationBatch = input.animation.value_or(
				type == HighResMvp::ManifestInputType::ANIMATION
			);
			continue;
		}

		if(input.mode != HighResMvp::ManifestInputMode::AUTO
			&& input.mode != HighResMvp::ManifestInputMode::DIRECTORY)
		{
			throw std::invalid_argument("Input mode requires a file.");
		}
		if(!std::filesystem::is_directory(sourcePath))
			throw std::invalid_argument("Input directory does not exist.");
		if(input.type == HighResMvp::ManifestInputType::AUTO)
			throw std::invalid_argument("Directory inputs require an explicit type.");

		for(const std::filesystem::path & file :
			scanDirectory(sourcePath, input.recursive, cancellation))
		{
			if(cancellation.isCancelled())
				break;
			const std::filesystem::path relative =
				std::filesystem::relative(file, sourcePath);
			const std::string relativeText = pathToUtf8(relative);
			if(!input.include.empty() && !matchesAny(relativeText, input.include))
				continue;
			if(matchesAny(relativeText, input.exclude))
				continue;
			if(input.type == HighResMvp::ManifestInputType::IMAGE && !supportedImage(file))
				continue;
			if(input.type == HighResMvp::ManifestInputType::ANIMATION && !supportedAnimation(file))
				continue;

			const std::string sourceKey = "file:" + lowerAscii(
				pathToUtf8(std::filesystem::weakly_canonical(file))
			);
			if(!seenSources.insert(sourceKey).second)
				continue;
			result.push_back(ResolvedAsset{
				&category,
				&input,
				input.id + "#" + std::to_string(result.size()),
				file,
				relative,
				input.type,
			});
			result.back().animationBatch = input.animation.value_or(
				input.type == HighResMvp::ManifestInputType::ANIMATION
			);
		}
	}
	return result;
}

const HighResMvp::ManifestMapping * findResourceMapping(
	const HighResMvp::Manifest & manifest,
	const ResolvedAsset & asset,
	int scale
)
{
	const HighResMvp::ManifestMapping * result = nullptr;
	for(const HighResMvp::ManifestMapping & mapping : manifest.mappings)
	{
		if(mapping.generic)
			continue;
		if(mapping.action != "replaceResource")
			continue;
		if(mapping.source.category != asset.category->id
			|| mapping.source.file != asset.definition->id)
			continue;
		if(!supportsScale(mapping.scales, scale)
			&& !mapping.scales.empty())
			continue;
		if(result != nullptr)
			throw std::invalid_argument(
				"Multiple replaceResource mappings target category/file '"
				+ asset.category->id + "/" + asset.definition->id + "' for scale "
				+ std::to_string(scale) + "."
			);
		result = &mapping;
	}
	return result;
}

const HighResMvp::ManifestMapping * findFrameMapping(
	const HighResMvp::Manifest & manifest,
	const ResolvedAsset & asset,
	size_t groupIndex,
	size_t frameIndex,
	int scale
)
{
	const HighResMvp::ManifestMapping * result = nullptr;
	for(const HighResMvp::ManifestMapping & mapping : manifest.mappings)
	{
		if(mapping.generic)
			continue;
		if(mapping.action != "replaceFrame")
			continue;
		if(mapping.source.category != asset.category->id
			|| mapping.source.file != asset.definition->id)
			continue;
		if(!mapping.source.groupIndex
			|| !mapping.source.frameIndex
			|| *mapping.source.groupIndex != groupIndex
			|| *mapping.source.frameIndex != frameIndex)
			continue;
		if(!supportsScale(mapping.scales, scale)
			&& !mapping.scales.empty())
			continue;
		if(result != nullptr)
			throw std::invalid_argument("Duplicate replaceFrame mapping.");
		result = &mapping;
	}
	return result;
}

int quantizationBits(
	const HighResMvp::Manifest & manifest,
	int sourceBits,
	bool seedVr2 = false,
	const std::optional<HighResMvp::ManifestQuantization> & fileQuantization = std::nullopt
)
{
	if(fileQuantization.has_value())
	{
		if(fileQuantization->mode == HighResMvp::QuantizationMode::NONE)
			return 8;
		if(fileQuantization->mode == HighResMvp::QuantizationMode::FIXED)
			return fileQuantization->bits;
		return sourceBits;
	}
	if(seedVr2
		|| manifest.generation.quantization.mode == QuantizationMode::NONE)
		return 8;
	if(manifest.generation.quantization.mode == QuantizationMode::FIXED)
		return manifest.generation.quantization.bits;
	return sourceBits;
}

bool warnUnsupported(
	const HighResMvp::Manifest & manifest,
	HighResMvp::GenerationEventSink & events,
	const std::string & message
)
{
	if(manifest.generation.unsupportedPolicy == UnsupportedPolicy::REJECT)
		throw std::invalid_argument(message);
	if(manifest.generation.unsupportedPolicy == UnsupportedPolicy::WARN)
		events.report(GenerationEvent{
			GenerationEventKind::WARNING,
			{},
			{},
			message,
		});
	return true;
}

bool usesRealEsrgan(const HighResMvp::Manifest & manifest)
{
	for(const HighResMvp::ManifestCategory & category : manifest.categories)
	{
		const bool realEsrganUpscale =
			category.algorithm == CategoryAlgorithm::REALESRGAN
			|| category.algorithm == CategoryAlgorithm::GFPGAN
			|| ((category.algorithm == CategoryAlgorithm::INHERIT
				|| category.algorithm == CategoryAlgorithm::SKIP)
				&& manifest.generation.pipeline.upscale
					== UpscaleMethod::REALESRGAN);
		if(realEsrganUpscale)
			return true;
	}
	if(manifest.generation.pipeline.upscale == UpscaleMethod::REALESRGAN
		&& std::any_of(
			manifest.mappings.begin(),
			manifest.mappings.end(),
			[](const HighResMvp::ManifestMapping & mapping)
			{
				if(!mapping.enabled)
					return false;
				if(HighResMvp::isSpecializedMappingAlgorithm(
					mapping.processing.algorithm
				))
					return true;
				return std::any_of(
					mapping.operations.begin(),
					mapping.operations.end(),
					[](const HighResMvp::ManifestMappingOperation & op)
					{
						return op.type == "upscale";
					}
				);
			}
		))
	{
		return true;
	}
	return false;
}

bool usesSeedVr2(const HighResMvp::Manifest & manifest)
{
	if(manifest.generation.pipeline.upscale == UpscaleMethod::SEEDVR2)
		return true;
	return std::any_of(
		manifest.categories.begin(),
		manifest.categories.end(),
		[](const HighResMvp::ManifestCategory & category)
		{
			return category.algorithm == CategoryAlgorithm::SEEDVR2_3B;
		}
	);
}

bool usesKandinsky(const HighResMvp::Manifest & manifest)
{
	if(manifest.generation.pipeline.upscale == UpscaleMethod::KANDINSKY_IMAGESR_20_FLASH)
		return true;
	return std::any_of(
		manifest.categories.begin(),
		manifest.categories.end(),
		[](const HighResMvp::ManifestCategory & category)
		{
			return category.algorithm == CategoryAlgorithm::KANDINSKY_IMAGESR_20_FLASH;
		}
	);
}

bool usesFaceRestoration(const HighResMvp::Manifest & manifest)
{
	for(const HighResMvp::ManifestCategory & category : manifest.categories)
	{
		if(category.algorithm == CategoryAlgorithm::GFPGAN)
			return true;
		if(manifest.generation.faceRestoration.enabled
			&& category.algorithm != CategoryAlgorithm::SKIP)
			return true;
	}
	return false;
}

PipelinePlan makePipelinePlan(
	const HighResMvp::Manifest & manifest,
	CategoryAlgorithm categoryAlgorithm
)
{
	const bool terrainSeam =
		categoryAlgorithm == CategoryAlgorithm::TERRAIN_SEAM_HD;
	UpscaleMethod upscale = manifest.generation.pipeline.upscale;
	if(categoryAlgorithm == CategoryAlgorithm::REALESRGAN
		|| categoryAlgorithm == CategoryAlgorithm::GFPGAN
		|| terrainSeam)
		upscale = UpscaleMethod::REALESRGAN;
	else if(categoryAlgorithm == CategoryAlgorithm::SEEDVR2_3B)
		upscale = UpscaleMethod::SEEDVR2;
	else if(categoryAlgorithm == CategoryAlgorithm::KANDINSKY_IMAGESR_20_FLASH)
		upscale = UpscaleMethod::KANDINSKY_IMAGESR_20_FLASH;
	const bool upscaleStage = upscale != UpscaleMethod::NONE;
	const bool faceRestoration =
		categoryAlgorithm == CategoryAlgorithm::GFPGAN
		|| (manifest.generation.faceRestoration.enabled
			&& categoryAlgorithm != CategoryAlgorithm::SKIP);
	const bool diffusionUpscale =
		upscale == UpscaleMethod::SEEDVR2
		|| upscale == UpscaleMethod::KANDINSKY_IMAGESR_20_FLASH
		|| categoryAlgorithm == CategoryAlgorithm::SEEDVR2_3B
		|| categoryAlgorithm == CategoryAlgorithm::KANDINSKY_IMAGESR_20_FLASH;
	const bool legacyDenoise = !upscaleStage && !faceRestoration;
	const bool denoise = !diffusionUpscale
		&& manifest.generation.denoise.enabled.value_or(legacyDenoise);

	return PipelinePlan{
		.name = "realesrgan-manifest",
		.decode = "decode.input",
		.prepare = "prepare.identity",
		.upscale = diffusionUpscale
			? "upscale.seedvr2"
			: upscale == UpscaleMethod::REALESRGAN
				? "upscale.realesrgan"
				: "upscale.identity",
		.reconstruct = faceRestoration
			? "reconstruct.gfpgan"
			: "reconstruct.identity",
		.postprocess = denoise
			? "postprocess.denoise"
			: "postprocess.identity",
		.downscale = "downscale.area",
		.encode = "encode.png",
		.commit = "commit.file",
	};
}

void validateRuntimeSupport(
	const HighResMvp::Manifest & manifest,
	HighResMvp::GenerationEventSink & events
)
{
	static const std::set<CategoryAlgorithm> supportedAlgorithms{
		CategoryAlgorithm::INHERIT,
		CategoryAlgorithm::REALESRGAN,
		CategoryAlgorithm::GFPGAN,
		CategoryAlgorithm::SEEDVR2_3B,
		CategoryAlgorithm::KANDINSKY_IMAGESR_20_FLASH,
		CategoryAlgorithm::TERRAIN_SEAM_HD,
		CategoryAlgorithm::SKIP,
	};
	for(const HighResMvp::ManifestCategory & category : manifest.categories)
	{
		if(!supportedAlgorithms.contains(category.algorithm))
		{
			warnUnsupported(
				manifest,
				events,
				"Category '" + category.id
					+ "' selects an unsupported algorithm."
			);
		}
	}

	for(const HighResMvp::ManifestMapping & mapping : manifest.mappings)
	{
		if(mapping.generic)
			continue;
		if(mapping.action != "replaceResource"
			&& mapping.action != "replaceFrame")
		{
			warnUnsupported(
				manifest,
				events,
				"Mapping action '" + mapping.action + "' is not implemented."
			);
		}
		if(!mapping.processing.operationTypes.empty())
		{
			warnUnsupported(
				manifest,
				events,
				"Mapping processing operations are not implemented."
			);
		}
		if(!mapping.processing.algorithm.empty()
			&& mapping.processing.algorithm != "realesrgan")
		{
			warnUnsupported(
				manifest,
				events,
				"Mapping processing algorithm '" + mapping.processing.algorithm
					+ "' is not implemented."
			);
		}
	}
}

void writeMappings(
	const std::filesystem::path & path,
	const HighResMvp::Manifest & manifest
)
{
	std::filesystem::create_directories(path.parent_path());
	std::ofstream output(path, std::ios::binary | std::ios::trunc);
	if(!output)
		throw std::runtime_error("Failed to write resolved mappings.");
	output << HighResMvp::encodeMappings(manifest.mappings) << '\n';
}
}

namespace HighResMvp
{
GenerationRunSummary runGenerationJob(
	const GenerationJob & manifest,
	const GenerationRunOptions & overrides,
	GenerationEventSink & events,
	CancellationToken & cancellation
)
{
	if(cancellation.isCancelled())
	{
		return GenerationRunSummary{
			.exitCode = 130,
			.cancelled = true,
		};
	}
	validateManifest(manifest);
	validateRuntimeSupport(manifest, events);

	const std::filesystem::path outputDirectory =
		resolveManifestPath(manifest, manifest.output.directory);
	const std::filesystem::path workDirectory =
		manifest.output.workDirectory.empty()
		? outputDirectory / L".work"
		: resolveManifestPath(manifest, manifest.output.workDirectory);
	std::shared_ptr<ImageMemoryCache> imageCache =
		manifest.execution.cacheMode == CacheMode::DISABLED
		? nullptr
		: std::make_shared<ImageMemoryCache>();

	const bool needsRealEsrgan = usesRealEsrgan(manifest);
	const bool needsSeedVr2Only = usesSeedVr2(manifest);
	const bool needsKandinsky = usesKandinsky(manifest);
	if(needsSeedVr2Only && needsKandinsky)
	{
		throw std::invalid_argument(
			"A single manifest cannot combine SeedVR2 and ImageSR-2.0 Flash."
		);
	}
	const bool needsSeedVr2 = needsSeedVr2Only || needsKandinsky;
	const bool needsFaceRestoration = usesFaceRestoration(manifest);
#if !defined(HIGHRES_REALESRGAN_HAS_GFPGAN)
	if(needsFaceRestoration)
		throw std::invalid_argument(
			"GFPGAN face enhancement is not available in this build."
		);
#endif

	std::filesystem::path modelDirectory;
	std::wstring model;
	if(needsRealEsrgan)
	{
		modelDirectory = overrides.modelDirectory;
		if(modelDirectory.empty() && !manifest.generation.realesrgan.modelDirectory.empty())
		{
			modelDirectory = resolveManifestPath(
				manifest,
				manifest.generation.realesrgan.modelDirectory
			);
		}
		if(modelDirectory.empty())
			modelDirectory = executableDirectory() / L"realesrgan" / L"models";

		model = overrides.model.value_or(
			HighResMvp::pathFromUtf8(
				manifest.generation.realesrgan.model
			).wstring()
		);
		if(!std::filesystem::is_regular_file(modelDirectory / (model + L".param"))
			|| !std::filesystem::is_regular_file(modelDirectory / (model + L".bin")))
		{
			throw std::invalid_argument("Real-ESRGAN X4 model files are missing.");
		}
	}

	std::filesystem::path seedVr2ModelDirectory;
	std::wstring seedVr2Model;
	if(needsSeedVr2)
	{
		seedVr2ModelDirectory = overrides.modelDirectory;
		if(seedVr2ModelDirectory.empty()
			&& !manifest.generation.realesrgan.modelDirectory.empty())
		{
			seedVr2ModelDirectory = resolveManifestPath(
				manifest,
				manifest.generation.realesrgan.modelDirectory
			);
		}
		if(seedVr2ModelDirectory.empty())
			seedVr2ModelDirectory =
				executableDirectory() / L"seedvr2" / L"models";
		seedVr2Model = overrides.model.value_or(
			needsKandinsky
				? std::wstring(L"kandinsky_imagesr_20_flash")
				: std::wstring(L"seedvr2_3b_int8")
		);
	}

	auto currentConfig = std::make_shared<MvpConfig>();
	currentConfig->modelDirectory = modelDirectory.empty()
		? seedVr2ModelDirectory
		: modelDirectory;
	currentConfig->model = model.empty() ? seedVr2Model : model;
	currentConfig->gpu = overrides.gpu.value_or(
		manifest.generation.realesrgan.gpuDevice
	);
	currentConfig->cache = imageCache;
	currentConfig->denoiseRadius = manifest.generation.denoise.radius;
	currentConfig->denoiseSpatialSigma =
		manifest.generation.denoise.spatialSigma;
	currentConfig->denoiseColorSigma =
		manifest.generation.denoise.colorSigma;
	currentConfig->seedVr2Precomputed = std::make_shared<ImageMemoryCache>(
		std::numeric_limits<size_t>::max()
	);
	if(needsRealEsrgan)
	{
		std::string backendError;
		currentConfig->realEsrganBackend = makeRealEsrganBackend(
			RealEsrganBackendConfiguration{
				modelDirectory,
				model,
				currentConfig->gpu,
			},
			backendError
		);
		if(currentConfig->realEsrganBackend == nullptr)
			throw std::invalid_argument(backendError);
		events.report(GenerationEvent{
			GenerationEventKind::LOG,
			{},
			{},
			"Real-ESRGAN backend: "
				+ currentConfig->realEsrganBackend->name(),
		});
	}
	if(needsSeedVr2)
	{
		std::string backendError;
		currentConfig->seedVr2Backend = makeSeedVr2Backend(
			SeedVr2BackendConfiguration{
				seedVr2ModelDirectory,
				seedVr2Model,
				currentConfig->gpu,
			},
			backendError
		);
		if(currentConfig->seedVr2Backend == nullptr)
			throw std::invalid_argument(backendError);
		events.report(GenerationEvent{
			GenerationEventKind::LOG,
			{},
			{},
			std::string(needsKandinsky ? "ImageSR-2.0 Flash backend: " : "SeedVR2 backend: ")
				+ currentConfig->seedVr2Backend->name(),
		});
	}
#if defined(HIGHRES_REALESRGAN_HAS_GFPGAN)
	if(needsFaceRestoration)
	{
		std::filesystem::path faceModelPath;
		if(!manifest.generation.faceRestoration.modelPath.empty())
		{
			faceModelPath = resolveManifestPath(
				manifest,
				manifest.generation.faceRestoration.modelPath
			);
			if(std::filesystem::is_directory(faceModelPath))
			{
				const QString found = GFPGANFaceRestorer::findModelPath(
					QString::fromStdWString(faceModelPath.wstring())
				);
				faceModelPath = found.isEmpty()
					? std::filesystem::path{}
					: std::filesystem::path(found.toStdWString());
			}
		}
		else
		{
			const std::filesystem::path discoveryDirectory =
				modelDirectory.empty()
					? executableDirectory()
					: modelDirectory;
			const QString found = GFPGANFaceRestorer::findModelPath(
				QString::fromStdWString(discoveryDirectory.wstring())
			);
			faceModelPath = found.isEmpty()
				? std::filesystem::path{}
				: std::filesystem::path(found.toStdWString());
		}
		if(faceModelPath.empty()
			|| !std::filesystem::is_regular_file(faceModelPath))
		{
			throw std::invalid_argument(
				"GFPGAN face restoration model is missing."
			);
		}

		GFPGANFaceRestorer::EDevice device =
			GFPGANFaceRestorer::EDevice::AUTO;
		switch(manifest.generation.faceRestoration.device)
		{
		case FaceRestorationDevice::CPU:
			device = GFPGANFaceRestorer::EDevice::CPU;
			break;
		case FaceRestorationDevice::GPU:
			device = GFPGANFaceRestorer::EDevice::GPU;
			break;
		case FaceRestorationDevice::AUTO:
			break;
		}

		auto restorer = std::make_shared<GFPGANFaceRestorer>();
		QString loadError;
		const QString faceModelPathQString =
			QString::fromStdWString(faceModelPath.wstring());
		if(!restorer->load(faceModelPathQString, device, loadError))
		{
			throw std::invalid_argument(
				"Failed to load GFPGAN face restoration model: "
					+ loadError.toStdString()
			);
		}
		currentConfig->faceRestorer = restorer;
		events.report(GenerationEvent{
			GenerationEventKind::LOG,
			{},
			{},
			"GFPGAN face restoration: "
				+ GFPGANFaceRestorer::modelDisplayName(faceModelPathQString)
					.toStdString()
				+ " (" + restorer->executionProvider().toStdString() + ")",
		});
	}
#endif

	PipelineRegistry registry;
	registry.registerDecode(
		"decode.input",
		[currentConfig]()
		{
			return std::make_shared<InputDecodeStage>(
				currentConfig->inputPath,
				currentConfig->quantizationBits,
				currentConfig->inputImage
			);
		}
	);
	registry.registerTransform(
		PipelineSlot::Prepare,
		"prepare.identity",
		[]() { return std::make_shared<IdentityTransformStage>("Prepare"); }
	);
	registry.registerTransform(
		PipelineSlot::Upscale,
		"upscale.realesrgan",
		[currentConfig]()
		{
			return std::make_shared<RealEsrganStage>(*currentConfig);
		}
	);
	if(needsSeedVr2)
	{
		registry.registerTransform(
			PipelineSlot::Upscale,
			"upscale.seedvr2",
			[currentConfig]()
			{
				return std::make_shared<SeedVr2Stage>(*currentConfig);
			}
		);
	}
	registry.registerTransform(
		PipelineSlot::Upscale,
		"upscale.identity",
		[]() { return std::make_shared<IdentityTransformStage>("Upscale"); }
	);
	registry.registerTransform(
		PipelineSlot::Reconstruct,
		"reconstruct.identity",
		[]() { return std::make_shared<IdentityTransformStage>("Reconstruct"); }
	);
#if defined(HIGHRES_REALESRGAN_HAS_GFPGAN)
	if(needsFaceRestoration)
	{
		registry.registerTransform(
			PipelineSlot::Reconstruct,
			"reconstruct.gfpgan",
			[currentConfig]()
			{
				return std::make_shared<GfpganStage>(*currentConfig);
			}
		);
	}
#endif
	registry.registerTransform(
		PipelineSlot::Postprocess,
		"postprocess.identity",
		[]() { return std::make_shared<IdentityTransformStage>("Postprocess"); }
	);
	registry.registerTransform(
		PipelineSlot::Postprocess,
		"postprocess.denoise",
		[currentConfig]()
		{
			return std::make_shared<DenoiseStage>(*currentConfig);
		}
	);
	registry.registerDownscale(
		"downscale.area",
		[currentConfig]()
		{
			return std::make_shared<FinalizeScaleStage>(*currentConfig);
		}
	);
	registry.registerEncode(
		"encode.png",
		[currentConfig]()
		{
			return std::make_shared<PngEncodeStage>(*currentConfig);
		}
	);
	registry.registerCommit(
		"commit.file",
		[currentConfig]()
		{
			return std::make_shared<FileCommitStage>(*currentConfig);
		}
	);

	ManifestProgressSink progress(events);
	StageContext context{cancellation, progress};
	std::error_code removeError;
	if(!manifest.output.resume || overrides.force || manifest.output.overwrite)
		std::filesystem::remove_all(workDirectory, removeError);

	size_t generated = 0;
	size_t skipped = 0;
	size_t failed = 0;
	std::mutex counterMutex;
	std::mutex pipelineConfigMutex;
	size_t jobIndex = 0;
	std::set<std::string> seenSources;
	std::set<std::string> outputKeys;
	const auto archiveCache = std::make_shared<SourceArchiveCache>();
	std::set<std::string> mappingSourceCategories;
	for(const ManifestMapping & mapping : manifest.mappings)
	{
		for(const ManifestMappingSource & source : mapping.sources)
			mappingSourceCategories.insert(source.category);
	}
	std::vector<ResolvedAsset> mappingAssets;
	std::vector<DiscoveredCategory> discoveredCategories;
	for(const ManifestCategory & category : manifest.categories)
	{
		if(cancellation.isCancelled())
			break;
		std::set<std::string> mappingSeenSources;
		std::vector<ResolvedAsset> assets = discoverAssets(
			manifest,
			category,
			category.algorithm == CategoryAlgorithm::SKIP
				? mappingSeenSources
				: seenSources,
			archiveCache,
			cancellation
		);
		if(cancellation.isCancelled())
			break;
		if(mappingSourceCategories.contains(category.id))
		{
			mappingAssets.insert(
				mappingAssets.end(),
				assets.begin(),
				assets.end()
			);
		}
		if(category.algorithm == CategoryAlgorithm::SKIP)
			continue;
		std::erase_if(
			assets,
			[&manifest](const ResolvedAsset & asset)
			{
				return (asset.type == ManifestInputType::ANIMATION
						&& !manifest.generation.animations.enabled)
					|| !selected(manifest, asset.category->id, asset.resourcePath);
			}
		);
		discoveredCategories.push_back(DiscoveredCategory{
			&category,
			std::move(assets),
		});
	}
	if(cancellation.isCancelled())
	{
		events.report(GenerationEvent{
			GenerationEventKind::LOG,
			{},
			{},
			"Canceled.",
		});
		return GenerationRunSummary{
			.exitCode = 130,
			.cancelled = true,
		};
	}

	std::map<
		std::pair<std::string, std::string>,
		const ResolvedAsset *
	> mappingAssetsById;
	for(const ResolvedAsset & asset : mappingAssets)
	{
		mappingAssetsById.try_emplace(
			std::pair{asset.category->id, asset.definition->id},
			&asset
		);
	}
	std::map<std::string, const ManifestCategory *> categoriesById;
	for(const ManifestCategory & category : manifest.categories)
		categoriesById.emplace(category.id, &category);
	std::map<std::string, CategoryOutputContext> categoryOutputs;
	std::map<std::string, bool> categoryDirty;
	std::map<std::string, std::set<std::string>> categoryExpectedOutputs;
	std::set<std::string> failedCategories;
	for(const DiscoveredCategory & discoveredCategory : discoveredCategories)
	{
		const ManifestCategory & category = *discoveredCategory.category;
		CategoryOutputContext outputContext;
		if(category.pack)
		{
			outputContext.packPath =
				outputDirectory / HighResMvp::pathFromUtf8(category.pack->path);
			if(isSubmodArchivePath(category.pack->path))
			{
				outputContext.stageDirectory = outputContext.packPath.parent_path()
					/ HighResMvp::pathFromUtf8(manifest.output.contentDirectory);
			}
			else
			{
				outputContext.stageDirectory =
					workDirectory / (L"category-" + std::to_wstring(jobIndex++));
			}
			if(overrides.force
				|| manifest.output.overwrite
				|| !manifest.output.resume)
			{
				std::filesystem::remove_all(
					outputContext.stageDirectory,
					removeError
				);
			}
			std::filesystem::create_directories(outputContext.stageDirectory);
			if(manifest.output.resume
				&& std::filesystem::is_regular_file(outputContext.packPath))
			{
				std::string readError;
				if(!HighResMvp::readZipArchive(
					outputContext.packPath,
					outputContext.archiveEntries,
					readError,
					&outputContext.archiveTimestamps
				))
				{
					throw std::runtime_error(
						"Failed to read pack '"
						+ category.pack->path
						+ "': "
						+ readError
					);
				}
			}
			outputContext.contentRoot = category.outputDirectory.empty()
				? outputContext.stageDirectory
				: outputContext.stageDirectory
					/ HighResMvp::pathFromUtf8(category.outputDirectory);
		}
		else
		{
			outputContext.contentRoot =
				outputDirectory
				/ HighResMvp::pathFromUtf8(manifest.output.contentDirectory)
				/ HighResMvp::pathFromUtf8(category.outputDirectory);
		}
		std::filesystem::create_directories(outputContext.contentRoot);
		if(!categoryOutputs.emplace(category.id, std::move(outputContext)).second)
		{
			throw std::invalid_argument(
				"Duplicate category output id '" + category.id + "'."
			);
		}
		categoryDirty.emplace(category.id, false);
	}
	const std::filesystem::path mappingContentRoot =
		outputDirectory / HighResMvp::pathFromUtf8(manifest.output.contentDirectory);
	std::filesystem::create_directories(mappingContentRoot);

	const auto categoryImageRelativeOutput = [
		&manifest
	](
		const ResolvedAsset & asset,
		int scale,
		size_t scaleCount
	) -> std::filesystem::path
	{
		const ManifestMapping * mapping = findResourceMapping(
			manifest,
			asset,
			scale
		);
		if(mapping != nullptr)
		{
			return imageOutputFile(
				HighResMvp::pathFromUtf8(mapping->target.resourceId),
				scale
			);
		}
		if(!asset.definition->output.empty())
		{
			if(scaleCount > 1
				&& !containsScaleToken(asset.definition->output))
			{
				throw std::invalid_argument(
					"File '" + asset.definition->id
					+ "' needs a {scale} token in output for multiple scales."
				);
			}
			return checkedRelativeOutput(
				replaceScaleToken(asset.definition->output, scale)
			);
		}
		return imageOutputFile(asset.resourcePath, scale);
	};
	const auto categoryAnimationBase = [
		&manifest
	](
		const ResolvedAsset & asset,
		int scale
	) -> std::filesystem::path
	{
		const ManifestMapping * resourceMapping = findResourceMapping(
			manifest,
			asset,
			scale
		);
		if(resourceMapping != nullptr)
		{
			return animationResourceBase(
				HighResMvp::pathFromUtf8(resourceMapping->target.resourceId)
			);
		}
		if(!asset.definition->output.empty())
		{
			return animationResourceBase(
				HighResMvp::pathFromUtf8(
					replaceScaleToken(asset.definition->output, scale)
				)
			);
		}
		return animationResourceBase(asset.resourcePath);
	};
	const auto categoryAnimationFrameOutput = [
		&manifest
	](
		const ResolvedAsset & asset,
		const std::filesystem::path & contentRoot,
		const std::filesystem::path & frameRoot,
		size_t groupIndex,
		size_t frameIndex,
		int scale
	) -> std::filesystem::path
	{
		const ManifestMapping * frameMapping = findFrameMapping(
			manifest,
			asset,
			groupIndex,
			frameIndex,
			scale
		);
		if(frameMapping != nullptr)
		{
			return contentRoot / imageOutputFile(
				HighResMvp::pathFromUtf8(frameMapping->target.resourceId),
				scale
			);
		}
		return frameRoot / animationFrameName(groupIndex, frameIndex);
	};
	const auto mappingTargetOutputPath = [](
		const ManifestMapping & mapping,
		const std::filesystem::path & mappingOutputRoot,
		bool animationTarget,
		int scale,
		const FrameReference & targetFrame
	) -> std::filesystem::path
	{
		if(animationTarget)
		{
			const std::filesystem::path animationRoot =
				mappingOutputRoot / animationScaleRoot(scale);
			const std::filesystem::path animationBase = animationResourceBase(
				HighResMvp::pathFromUtf8(mapping.target.resourceId)
			);
			return animationRoot
				/ animationBase
				/ animationFrameName(targetFrame.first, targetFrame.second);
		}
		return mappingOutputRoot
			/ imageOutputFile(
				HighResMvp::pathFromUtf8(mapping.target.resourceId),
				scale
			);
	};

	std::set<std::string> categoryOutputPaths;
	size_t totalUnits = 0;
	for(const DiscoveredCategory & category : discoveredCategories)
	{
		const auto outputContext = categoryOutputs.find(category.category->id);
		const std::filesystem::path & contentRoot = outputContext->second.contentRoot;
		for(const ResolvedAsset & asset : category.assets)
		{
			const std::vector<int> & scales =
				outputScales(manifest, *asset.definition);
			if(asset.type == ManifestInputType::ANIMATION)
			{
				DefAnimation animation;
				std::string error;
				if(!decodeAssetAnimation(asset, animation, error))
				{
					asset.sourceBytes.reset();
					totalUnits += scales.size();
					continue;
				}
				const std::vector<FrameReference> frames =
					animationFrameOrder(animation);
				asset.sourceBytes.reset();
				if(frames.empty())
				{
					totalUnits += scales.size();
					continue;
				}
				for(const int scale : scales)
				{
					const std::filesystem::path base =
						categoryAnimationBase(asset, scale);
					const std::filesystem::path frameRoot =
						contentRoot / animationScaleRoot(scale) / base;
					for(const FrameReference & frame : frames)
					{
						const std::filesystem::path frameOutput =
							categoryAnimationFrameOutput(
								asset,
								contentRoot,
								frameRoot,
								frame.first,
								frame.second,
								scale
							);
						categoryOutputPaths.insert(
							normalizedOutputPath(frameOutput)
						);
						++totalUnits;
					}
				}
			}
			else
			{
				for(const int scale : scales)
				{
					const std::filesystem::path output =
						contentRoot
						/ categoryImageRelativeOutput(
							asset,
							scale,
							scales.size()
						);
					categoryOutputPaths.insert(normalizedOutputPath(output));
					++totalUnits;
				}
			}
		}
		if(category.category->pack)
			++totalUnits;
	}
	// Mappings that override a selected category asset share its unit count instead of double-counting.
	std::set<std::string> claimedCategoryOutputs;
	for(const ManifestMapping & mapping : manifest.mappings)
	{
		if(!mapping.generic || !mapping.enabled || mapping.sources.empty())
			continue;

		const std::vector<int> & scales =
			mapping.scales.empty() ? manifest.generation.scales : mapping.scales;
		const auto sourceIt = mappingAssetsById.find(
			std::pair{
				mapping.sources.front().category,
				mapping.sources.front().file,
			}
		);
		if(sourceIt == mappingAssetsById.end())
		{
			totalUnits += scales.size();
			continue;
		}
		const ResolvedAsset & firstSource = *sourceIt->second;
		const bool animationTarget =
			mappingTargetIsAnimation(mapping, firstSource);
		std::filesystem::path mappingOutputRoot = mappingContentRoot;
		if(!mapping.target.category.empty())
		{
			const auto outputContext = categoryOutputs.find(
				mapping.target.category
			);
			if(outputContext != categoryOutputs.end())
				mappingOutputRoot = outputContext->second.contentRoot;
		}

		std::vector<FrameReference> targetFrames;
		if(mapping.scope == "frame")
		{
			targetFrames.emplace_back(
				*mapping.target.groupIndex,
				*mapping.target.frameIndex
			);
		}
		else if(animationTarget)
		{
			DefAnimation sourceAnimation;
			std::string error;
			if(firstSource.type == ManifestInputType::ANIMATION
				&& decodeAssetAnimation(firstSource, sourceAnimation, error))
			{
				targetFrames = animationFrameOrder(sourceAnimation);
			}
			firstSource.sourceBytes.reset();
			if(targetFrames.empty())
			{
				totalUnits += scales.size();
				continue;
			}
		}
		else
		{
			targetFrames.emplace_back(0, 0);
		}

		for(const int scale : scales)
		{
			for(const FrameReference & targetFrame : targetFrames)
			{
				const std::string outputKey = normalizedOutputPath(
					mappingTargetOutputPath(
						mapping,
						mappingOutputRoot,
						animationTarget,
						scale,
						targetFrame
					)
				);
				if(categoryOutputPaths.contains(outputKey)
					&& claimedCategoryOutputs.insert(outputKey).second)
				{
					continue;
				}
				++totalUnits;
			}
		}
	}

	struct CachedSourceHash
	{
		std::string hash;
		ImageDecodeTimings timings;
	};
	std::map<std::string, CachedSourceHash> sourceHashCache;
	const auto sourceHashFor = [
		&sourceHashCache
	](const ResolvedAsset & asset) -> const CachedSourceHash &
	{
		const std::string key = assetSourceKey(asset);
		const auto existing = sourceHashCache.find(key);
		if(existing != sourceHashCache.end())
			return existing->second;

		CachedSourceHash result;
		DecodedImage image;
		std::string error;
		if(decodeAssetImage(asset, image, error, &result.timings))
			result.hash = hashImage(image);
		return sourceHashCache.emplace(key, std::move(result)).first->second;
	};

	const auto runAsset = [
		&manifest,
		&currentConfig,
		&registry,
		&context,
		&events,
		&generated,
		&failed,
		&counterMutex,
		&pipelineConfigMutex
	](
		const std::filesystem::path & source,
		std::shared_ptr<const DecodedImage> sourceImage,
		const std::filesystem::path & output,
		int scale,
		int bits,
		const std::string & requestId,
		const std::string & resourcePath,
		const std::string & category,
		const std::string & originPath,
		const std::string & originEntry,
		const std::string & resourceType,
		const PipelinePlan & plan,
		bool terrainTile,
		std::shared_ptr<const HighResMvp::TerrainTileFamily> terrainFamily,
		uint32_t terrainFrameIndex,
		std::optional<int> seedVr2Seed = std::nullopt,
		std::optional<ManifestEdgeFeather> edgeFeather = std::nullopt,
		std::optional<ManifestDenoise> denoiseOverride = std::nullopt
	)
	{
		const auto assetStarted = std::chrono::steady_clock::now();
		const int64_t sourceBytes = sourceImage
			? static_cast<int64_t>(sourceImage->pixels.size())
			: fileBytes(source);
		Result<PipelineRecipe> built;
		{
			std::lock_guard lock(pipelineConfigMutex);
			const ManifestDenoise & activeDenoise =
				denoiseOverride.has_value()
					? *denoiseOverride
					: manifest.generation.denoise;
			PipelinePlan effectivePlan = plan;
			if(denoiseOverride.has_value())
			{
				effectivePlan.postprocess =
					denoiseOverride->enabled.value_or(false)
						? "postprocess.denoise"
						: "postprocess.identity";
			}
			currentConfig->inputPath =
				sourceImage ? std::filesystem::path{} : source;
			currentConfig->inputImage = std::move(sourceImage);
			currentConfig->outputPath = output;
			currentConfig->scale = scale;
			currentConfig->seedVr2Seed = seedVr2Seed;
			currentConfig->quantizationBits = bits;
			currentConfig->denoiseRadius = activeDenoise.radius;
			currentConfig->denoiseSpatialSigma = activeDenoise.spatialSigma;
			currentConfig->denoiseColorSigma = activeDenoise.colorSigma;
			currentConfig->terrainTile = terrainTile;
			currentConfig->edgeFeather =
				!terrainTile && edgeFeather.has_value() && !edgeFeather->empty()
					? std::move(edgeFeather)
					: std::nullopt;
			currentConfig->preserveMineDetail =
				!terrainTile && isOreMineSpriteResource(resourcePath);
			currentConfig->restoreCutoutEdgeColors =
				!terrainTile;
			currentConfig->terrainFamily = std::move(terrainFamily);
			currentConfig->terrainFrameIndex = terrainFrameIndex;
			built = registry.build(effectivePlan);
		}
		if(!built)
		{
			events.report(GenerationEvent{
				GenerationEventKind::ERROR_MESSAGE,
				built.error().stage,
				requestId,
				built.error().message,
			});
			{
				std::lock_guard lock(counterMutex);
				++failed;
			}
			return false;
		}

		AssetRequest request;
		request.id = requestId;
		request.targetScale = scale;
		PipelineRunner runner;
		const RunReport report = runner.run(
			std::move(built).value(),
			{request},
			context
		);
		if(report.failures.empty() && report.committed.size() == 1)
		{
			{
				std::lock_guard lock(counterMutex);
				++generated;
			}
			const int64_t durationMs =
				std::chrono::duration_cast<std::chrono::milliseconds>(
					std::chrono::steady_clock::now() - assetStarted
				).count();
			GenerationEvent event{
				GenerationEventKind::RESOURCE_GENERATED,
				"Commit",
				requestId,
				{},
				1,
				1,
				scale,
				std::nullopt,
				pathToUtf8(output),
				durationMs,
				sourceBytes,
				fileBytes(output),
			};
			const auto timing = report.timings.find(requestId);
			if(timing != report.timings.end())
			{
				const RunReport::AssetTiming & assetTiming = timing->second;
				const auto stageTime = [&assetTiming](const char * stage)
				{
					const auto value = assetTiming.stageUs.find(stage);
					return value == assetTiming.stageUs.end() ? int64_t{-1} : value->second;
				};
				event.contentHash = assetTiming.contentHash;
				event.sourceReadUs = assetTiming.sourceReadUs;
				event.decodeUs = assetTiming.decodeUs;
				event.prepareUs = stageTime("Prepare");
				event.upscaleUs = stageTime("Upscale");
				event.reconstructUs = stageTime("Reconstruct");
				event.postprocessUs = stageTime("Postprocess");
				event.downscaleUs = stageTime("Downscale");
				event.encodeUs = stageTime("Encode");
				event.commitUs = stageTime("Commit");
			}
			event.sourcePath = source.empty()
				? resourcePath
				: pathToUtf8(source);
			event.resourcePath = resourcePath;
			event.category = category;
			event.sourceArchive = originPath;
			event.sourceEntry = originEntry;
			event.resourceType = resourceType;
			events.report(event);
			return true;
		}
		{
			std::lock_guard lock(counterMutex);
			++failed;
		}
		for(const StageError & failure : report.failures)
		{
			events.report(GenerationEvent{
				GenerationEventKind::ERROR_MESSAGE,
				failure.stage,
				requestId,
				failure.message,
				0,
				0,
				scale,
			});
		}
		return false;
	};

	size_t completedUnits = 0;
	const std::chrono::steady_clock::time_point runStarted =
		std::chrono::steady_clock::now();
	std::atomic<int64_t> specializedAnimCacheFiles{0};
	std::atomic<int64_t> specializedAnimCacheBytes{0};
	std::atomic<int64_t> loadedGeneratedPackFiles{0};
	std::atomic<int64_t> loadedGeneratedPackBytes{0};
	std::atomic<int64_t> lastCacheMetricsReportMs{-1000};
	const auto reportCacheMetrics = [
		&events,
		&currentConfig,
		&archiveCache,
		&specializedAnimCacheFiles,
		&specializedAnimCacheBytes,
		&loadedGeneratedPackFiles,
		&loadedGeneratedPackBytes,
		&lastCacheMetricsReportMs,
		runStarted
	](bool force = false)
	{
		const int64_t nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
			std::chrono::steady_clock::now() - runStarted
		).count();
		if(!force)
		{
			int64_t previousMs = lastCacheMetricsReportMs.load(std::memory_order_relaxed);
			if(nowMs - previousMs < 250)
				return;
			if(!lastCacheMetricsReportMs.compare_exchange_strong(
				previousMs,
				nowMs,
				std::memory_order_relaxed
			))
			{
				return;
			}
		}
		else
		{
			lastCacheMetricsReportMs.store(nowMs, std::memory_order_relaxed);
		}

		int64_t totalFiles = 0;
		int64_t totalBytes = 0;
		if(currentConfig && currentConfig->cache)
		{
			const auto stats = currentConfig->cache->stats();
			totalFiles += static_cast<int64_t>(stats.entryCount);
			totalBytes += static_cast<int64_t>(stats.totalBytes);
		}
		if(currentConfig && currentConfig->seedVr2Precomputed)
		{
			const auto stats = currentConfig->seedVr2Precomputed->stats();
			totalFiles += static_cast<int64_t>(stats.entryCount);
			totalBytes += static_cast<int64_t>(stats.totalBytes);
		}
		totalFiles += std::max<int64_t>(
			0,
			specializedAnimCacheFiles.load(std::memory_order_relaxed)
		);
		totalBytes += std::max<int64_t>(
			0,
			specializedAnimCacheBytes.load(std::memory_order_relaxed)
		);
		totalFiles += std::max<int64_t>(
			0,
			loadedGeneratedPackFiles.load(std::memory_order_relaxed)
		);
		totalBytes += std::max<int64_t>(
			0,
			loadedGeneratedPackBytes.load(std::memory_order_relaxed)
		);
		if(archiveCache)
		{
			totalFiles += std::max<int64_t>(
				0,
				archiveCache->cachedFileCount.load(std::memory_order_relaxed)
			);
			totalBytes += std::max<int64_t>(
				0,
				archiveCache->cachedBytes.load(std::memory_order_relaxed)
			);
		}
		GenerationEvent metricEvent;
		metricEvent.kind = GenerationEventKind::METRICS;
		metricEvent.stage = "Cache";
		metricEvent.cacheFileCount = totalFiles;
		metricEvent.cacheSizeBytes = totalBytes;
		events.report(metricEvent);
	};
	struct CacheMetricsResetGuard
	{
		GenerationEventSink & events;
		~CacheMetricsResetGuard()
		{
			GenerationEvent metricEvent;
			metricEvent.kind = GenerationEventKind::METRICS;
			metricEvent.stage = "Cache";
			metricEvent.cacheFileCount = 0;
			metricEvent.cacheSizeBytes = 0;
			events.report(metricEvent);
		}
	} cacheMetricsResetGuard{events};
	reportCacheMetrics(true);
	const auto reportCompletedUnit = [
		&events,
		&completedUnits,
		&reportCacheMetrics,
		totalUnits,
		runStarted
	](const std::string & assetId, int scale, std::string stage = "Run")
	{
		++completedUnits;
		std::optional<int64_t> remainingMs;
		if(completedUnits >= totalUnits)
		{
			remainingMs = 0;
		}
		else if(completedUnits > 0)
		{
			const int64_t elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
				std::chrono::steady_clock::now() - runStarted
			).count();
			if(elapsedMs >= 1000)
			{
				remainingMs = elapsedMs
					* static_cast<int64_t>(totalUnits - completedUnits)
					/ static_cast<int64_t>(completedUnits);
			}
		}
		events.report(GenerationEvent{
			GenerationEventKind::PROGRESS,
			std::move(stage),
			assetId,
			{},
			completedUnits,
			totalUnits,
			scale,
			remainingMs,
		});
		reportCacheMetrics(false);
	};
	if(totalUnits > 0)
	{
		events.report(GenerationEvent{
			GenerationEventKind::PROGRESS,
			"Run",
			{},
			{},
			0,
			totalUnits,
			0,
			std::nullopt,
		});
	}

	class AssetTaskQueue
	{
	public:
		AssetTaskQueue(
			size_t workerCount,
			size_t maxPending,
			GenerationEventSink & events,
			size_t & failed,
			std::mutex & counterMutex
		)
			: maxPending(std::max<size_t>(1, maxPending))
			, events(events)
			, failed(failed)
			, counterMutex(counterMutex)
		{
			const size_t threads = std::max<size_t>(1, workerCount);
			workers.reserve(threads);
			for(size_t index = 0; index < threads; ++index)
			{
				workers.emplace_back([this]()
				{
					workerLoop();
				});
			}
		}

		~AssetTaskQueue()
		{
			drain();
			{
				std::lock_guard lock(queueMutex);
				stopping = true;
			}
			workAvailable.notify_all();
			for(std::thread & worker : workers)
			{
				if(worker.joinable())
					worker.join();
			}
		}

		void enqueue(
			std::string assetId,
			std::function<bool()> task,
			std::function<void(bool)> completed
		)
		{
			drainReady();
			while(inFlight >= maxPending)
				waitOne();

			{
				std::lock_guard lock(queueMutex);
				workQueue.push_back(QueuedTask{
					std::move(assetId),
					std::move(task),
					std::move(completed),
				});
			}
			++inFlight;
			workAvailable.notify_one();
		}

		void drain()
		{
			while(inFlight > 0)
				waitOne();
		}

	private:
		struct QueuedTask
		{
			std::string assetId;
			std::function<bool()> task;
			std::function<void(bool)> completed;
		};

		struct CompletedTask
		{
			std::string assetId;
			std::function<void(bool)> completed;
			bool result = false;
			std::string errorMessage;
		};

		void workerLoop()
		{
			for(;;)
			{
				QueuedTask current;
				{
					std::unique_lock lock(queueMutex);
					workAvailable.wait(lock, [this]()
					{
						return stopping || !workQueue.empty();
					});
					if(stopping && workQueue.empty())
						return;
					current = std::move(workQueue.front());
					workQueue.pop_front();
				}

				CompletedTask finished;
				finished.assetId = std::move(current.assetId);
				finished.completed = std::move(current.completed);
				try
				{
					finished.result = current.task();
				}
				catch(const std::exception & exception)
				{
					finished.errorMessage = exception.what();
					finished.result = false;
				}
				catch(...)
				{
					finished.errorMessage = "Unknown exception while running an asset task.";
					finished.result = false;
				}

				{
					std::lock_guard lock(queueMutex);
					completedQueue.push_back(std::move(finished));
				}
				completionAvailable.notify_one();
			}
		}

		void dispatchCompleted(CompletedTask & finished)
		{
			--inFlight;
			if(!finished.errorMessage.empty())
			{
				events.report(GenerationEvent{
					GenerationEventKind::ERROR_MESSAGE,
					"Scheduler",
					finished.assetId,
					finished.errorMessage,
				});
				std::lock_guard lock(counterMutex);
				++failed;
			}
			if(finished.completed)
				finished.completed(finished.result);
		}

		void drainReady()
		{
			std::deque<CompletedTask> ready;
			{
				std::lock_guard lock(queueMutex);
				if(completedQueue.empty())
					return;
				ready.swap(completedQueue);
			}
			for(CompletedTask & finished : ready)
				dispatchCompleted(finished);
		}

		void waitOne()
		{
			if(inFlight == 0)
				return;
			std::deque<CompletedTask> ready;
			{
				std::unique_lock lock(queueMutex);
				completionAvailable.wait(lock, [this]()
				{
					return !completedQueue.empty();
				});
				ready.swap(completedQueue);
			}
			for(CompletedTask & finished : ready)
				dispatchCompleted(finished);
		}

		size_t maxPending = 1;
		size_t inFlight = 0;
		bool stopping = false;
		std::mutex queueMutex;
		std::condition_variable workAvailable;
		std::condition_variable completionAvailable;
		std::deque<QueuedTask> workQueue;
		std::deque<CompletedTask> completedQueue;
		std::vector<std::thread> workers;
		GenerationEventSink & events;
		size_t & failed;
		std::mutex & counterMutex;
	};
	const size_t assetWorkerCount = std::clamp<size_t>(
		std::thread::hardware_concurrency(),
		8,
		12
	);
	AssetTaskQueue assetTasks(
		assetWorkerCount,
		assetWorkerCount * 2,
		events,
		failed,
		counterMutex
	);

	std::map<
		std::pair<std::string, std::string>,
		const ResolvedAsset *
	> assetsById;
	std::set<std::string> fullAnimationLayouts;
	for(const DiscoveredCategory & discoveredCategory : discoveredCategories)
	{
		const auto outputContext = categoryOutputs.find(
			discoveredCategory.category->id
		);
		if(outputContext == categoryOutputs.end())
			continue;
		for(const ResolvedAsset & asset : discoveredCategory.assets)
		{
			if(asset.type != ManifestInputType::ANIMATION)
				continue;
			for(const int scale : outputScales(manifest, *asset.definition))
			{
				const std::filesystem::path animationBase =
					categoryAnimationBase(asset, scale);
				const std::filesystem::path layout =
					outputContext->second.contentRoot
					/ animationScaleRoot(scale)
					/ (animationBase.generic_wstring() + L".JSON");
				fullAnimationLayouts.insert(normalizedOutputPath(layout));
			}
		}
	}
	for(const ResolvedAsset & asset : mappingAssets)
	{
		assetsById.try_emplace(
			std::pair{
				asset.category->id,
				asset.definition->id,
			},
			&asset
		);
	}
	const auto registerOutput = [
		&outputKeys,
		&categoryExpectedOutputs
	](
		const std::string & category,
		const std::filesystem::path & output
	)
	{
		const std::string key = pathToUtf8(output.lexically_normal());
		if(!outputKeys.insert(key).second)
			return;
		if(!category.empty())
			categoryExpectedOutputs[category].insert(key);
	};

	std::set<std::string> handledMappedOutputs;
	std::set<std::string> changedMappedOutputs;
	std::set<std::string> failedMappedOutputs;

	const auto normalizedDirectoryKey = [](const std::filesystem::path & path)
	{
		std::string key = normalizedOutputPath(path);
		while(key.size() > 1 && (key.back() == '/' || key.back() == '\\'))
			key.pop_back();
		return key;
	};
	std::set<std::string> mappingTargetCategories;
	std::set<std::string> mappingTargetOutputRoots;
	for(const ManifestMapping & mapping : manifest.mappings)
	{
		if(!mapping.generic || !mapping.enabled)
			continue;
		if(mapping.target.category.empty())
		{
			mappingTargetOutputRoots.insert(
				normalizedDirectoryKey(mappingContentRoot)
			);
		}
		else
		{
			mappingTargetCategories.insert(mapping.target.category);
			const auto outputContext = categoryOutputs.find(
				mapping.target.category
			);
			if(outputContext != categoryOutputs.end())
			{
				mappingTargetOutputRoots.insert(
					normalizedDirectoryKey(outputContext->second.contentRoot)
				);
			}
		}
	}
	for(const DiscoveredCategory & discovered : discoveredCategories)
	{
		const auto outputContext = categoryOutputs.find(discovered.category->id);
		if(outputContext != categoryOutputs.end()
			&& mappingTargetOutputRoots.contains(
				normalizedDirectoryKey(outputContext->second.contentRoot)
			))
		{
			mappingTargetCategories.insert(discovered.category->id);
		}
	}

	std::set<std::string> pendingOverwriteRelativePaths;
	if(overrides.force || manifest.output.overwrite || !manifest.output.resume)
	{
		for(const DiscoveredCategory & discovered : discoveredCategories)
		{
			if(!mappingTargetCategories.contains(discovered.category->id))
				continue;
			for(const ResolvedAsset & asset : discovered.assets)
			{
				if(asset.type != ManifestInputType::IMAGE)
					continue;
				const std::vector<int> & assetScales =
					outputScales(manifest, *asset.definition);
				for(const int assetScale : assetScales)
				{
					const std::filesystem::path rel =
						categoryImageRelativeOutput(
							asset,
							assetScale,
							assetScales.size()
						);
					pendingOverwriteRelativePaths.insert(
						lowerAscii(pathToUtf8(rel.lexically_normal()))
					);
				}
			}
		}
	}

	struct GeneratedImageLocation
	{
		std::filesystem::path path;
		std::string zipEntry;
	};
	bool generatedSourcesIndexed = false;
	std::map<std::string, GeneratedImageLocation> generatedSourcesByRelativePath;
	std::map<std::string, HighResMvp::ZipArchiveEntries> loadedGeneratedPacks;
	std::atomic<size_t> reusedGeneratedSourceCount{0};

	const auto indexLooseGeneratedDirectory = [
		&generatedSourcesByRelativePath
	](const std::filesystem::path & root, bool overwriteExisting)
	{
		std::error_code ec;
		if(root.empty() || !std::filesystem::is_directory(root, ec))
			return;
		for(std::filesystem::recursive_directory_iterator it(
				root,
				std::filesystem::directory_options::skip_permission_denied,
				ec
			),
			end;
			it != end;
			it.increment(ec))
		{
			if(ec)
			{
				ec.clear();
				continue;
			}
			if(!it->is_regular_file(ec))
				continue;
			const std::filesystem::path filePath = it->path();
			if(lowerAscii(pathToUtf8(filePath.extension())) != ".png")
				continue;
			const std::filesystem::path rel =
				std::filesystem::relative(filePath, root, ec).lexically_normal();
			if(ec || rel.empty() || rel.native().starts_with(L".."))
				continue;
			const std::string key = lowerAscii(pathToUtf8(rel));
			if(overwriteExisting)
				generatedSourcesByRelativePath[key] = GeneratedImageLocation{filePath, {}};
			else
				generatedSourcesByRelativePath.try_emplace(
					key,
					GeneratedImageLocation{filePath, {}}
				);
		}
	};
	const auto indexGeneratedZipPack = [
		&generatedSourcesByRelativePath
	](const std::filesystem::path & packPath, bool overwriteExisting)
	{
		std::error_code ec;
		if(packPath.empty() || !std::filesystem::is_regular_file(packPath, ec))
			return;
		std::vector<std::string> entryPaths;
		std::string listError;
		if(!HighResMvp::listZipArchiveEntries(packPath, entryPaths, listError))
			return;
		for(const std::string & entryPath : entryPaths)
		{
			const std::string key = lowerAscii(entryPath);
			if(key.size() < 4 || key.compare(key.size() - 4, 4, ".png") != 0)
				continue;
			if(overwriteExisting)
				generatedSourcesByRelativePath[key] =
					GeneratedImageLocation{packPath, entryPath};
			else
				generatedSourcesByRelativePath.try_emplace(
					key,
					GeneratedImageLocation{packPath, entryPath}
				);
		}
	};
	const auto ensureGeneratedSourcesIndexed = [&]()
	{
		if(generatedSourcesIndexed)
			return;
		generatedSourcesIndexed = true;

		std::error_code ec;
		const std::filesystem::path modsRoot = outputDirectory / L"mods";
		if(std::filesystem::is_directory(modsRoot, ec))
		{
			for(std::filesystem::recursive_directory_iterator it(
					modsRoot,
					std::filesystem::directory_options::skip_permission_denied,
					ec
				),
				end;
				it != end;
				it.increment(ec))
			{
				if(ec)
				{
					ec.clear();
					continue;
				}
				if(it->is_regular_file(ec)
					&& lowerAscii(pathToUtf8(it->path().filename())) == "content.zip")
				{
					indexGeneratedZipPack(it->path(), false);
				}
				else if(it->is_directory(ec)
					&& lowerAscii(pathToUtf8(it->path().filename())) == "content")
				{
					indexLooseGeneratedDirectory(it->path(), true);
				}
			}
		}
		indexLooseGeneratedDirectory(mappingContentRoot, true);
		for(const auto & [categoryId, outputContext] : categoryOutputs)
		{
			const bool generatedInPassOne =
				!mappingTargetCategories.contains(categoryId);
			if(!outputContext.packPath.empty())
				indexGeneratedZipPack(outputContext.packPath, generatedInPassOne);
			indexLooseGeneratedDirectory(
				outputContext.contentRoot,
				generatedInPassOne
			);
		}
	};

	const auto runMappings = [&]()
	{
	struct MappingAnimationOutput
	{
		std::filesystem::path layout;
		std::filesystem::path basepath;
		std::filesystem::path defFile;
		std::map<size_t, std::map<size_t, std::filesystem::path>> frames;
		std::string category;
		const CategoryOutputContext * outputContext = nullptr;
		bool changed = false;
	};
	struct CachedSpecializedAnimation
	{
		HighResMvp::MappingAnimationPtr animation;
		int64_t bytes = 0;
	};
	struct AnimationFrameRequirement
	{
		bool allFrames = false;
		std::set<FrameReference> frames;
	};
	std::map<std::string, MappingAnimationOutput> mappingAnimations;
	std::map<std::string, CachedSpecializedAnimation> specializedAnimations;
	std::mutex specializedAnimationMutex;
	std::mutex generatedPackMutex;
	std::mutex faceRestorerMutex;
	bool stopMappingsOnError = false;
	const std::filesystem::path noStageDirectory;
	const HighResMvp::ZipArchiveEntries noArchiveEntries;

	// Pre-analyze animation cache dependencies so each cached DEF is released
	// immediately after its last dependent mapping completes, and pull forward
	// subsequent mappings that share the same source animation cache key.
	const auto isJsonInteger = [](const discord::json::Value * field) -> bool
	{
		if(field == nullptr || !field->is_number())
			return false;
		const double num = field->num();
		return num == static_cast<double>(static_cast<int64_t>(num));
	};
	const auto hasValidAdventureCrop = [&](const discord::json::Value * metaObj) -> bool
	{
		if(metaObj == nullptr || !metaObj->is_object())
			return false;
		const discord::json::Value * crop = metaObj->get("crop");
		if(crop == nullptr || !crop->is_object())
			return false;
		const discord::json::Value * x = crop->get("x");
		const discord::json::Value * y = crop->get("y");
		const discord::json::Value * w = crop->get("width");
		const discord::json::Value * h = crop->get("height");
		return isJsonInteger(x)
			&& isJsonInteger(y)
			&& isJsonInteger(w)
			&& isJsonInteger(h)
			&& static_cast<int64_t>(w->num()) > 0
			&& static_cast<int64_t>(h->num()) > 0;
	};

	std::vector<size_t> activeMappings;
	activeMappings.reserve(manifest.mappings.size());
	std::vector<std::vector<std::string>> mappingAnimDeps(manifest.mappings.size());
	std::vector<std::string> mappingPrimaryDepKey(manifest.mappings.size());
	std::unordered_map<std::string, AnimationFrameRequirement> animFrameRequirements;
	std::unordered_map<std::string, std::vector<size_t>> mappingsByPrimaryKey;

	for(size_t mappingIndex = 0; mappingIndex < manifest.mappings.size(); ++mappingIndex)
	{
		const ManifestMapping & mapping = manifest.mappings[mappingIndex];
		if(!mapping.generic || !mapping.enabled)
			continue;
		activeMappings.push_back(mappingIndex);

		std::map<std::string, const ResolvedAsset *> roleAssets;
		std::map<std::string, const ManifestMappingSource *> roleSources;
		for(const ManifestMappingSource & source : mapping.sources)
		{
			const auto found = assetsById.find(std::pair{source.category, source.file});
			if(found != assetsById.end())
			{
				roleAssets[source.role] = found->second;
				roleSources[source.role] = &source;
			}
		}

		discord::json::Value metaValue;
		const discord::json::Value * metaObj = nullptr;
		if(!mapping.metadataJson.empty())
		{
			discord::json::Parser parser;
			if(parser.parse(mapping.metadataJson, metaValue) && metaValue.is_object())
				metaObj = &metaValue;
		}

		const auto addAnimDep = [&](
			const std::string & role,
			bool allFrames,
			const std::vector<FrameReference> & specificFrames,
			bool preferPrimary
		)
		{
			const auto assetIt = roleAssets.find(role);
			if(assetIt == roleAssets.end()
				|| assetIt->second == nullptr
				|| assetIt->second->type != ManifestInputType::ANIMATION)
			{
				return;
			}
			const std::string & key = assetIt->second->runtimeId;
			auto & deps = mappingAnimDeps[mappingIndex];
			if(std::find(deps.begin(), deps.end(), key) == deps.end())
				deps.push_back(key);
			if(preferPrimary && mappingPrimaryDepKey[mappingIndex].empty())
				mappingPrimaryDepKey[mappingIndex] = key;

			auto & req = animFrameRequirements[key];
			if(allFrames || specificFrames.empty())
			{
				req.allFrames = true;
			}
			else if(!req.allFrames)
			{
				for(const FrameReference & frameRef : specificFrames)
					req.frames.insert(frameRef);
			}
		};

		const std::string & alg = mapping.processing.algorithm;
		if(alg == "special.adventure-frame")
		{
			if(!hasValidAdventureCrop(metaObj))
			{
				std::vector<FrameReference> srcFrames;
				bool srcAll = false;
				if(metaObj != nullptr)
				{
					const discord::json::Value * rg = metaObj->get("referenceSourceGroup");
					const discord::json::Value * rf = metaObj->get("referenceSourceFrame");
					if(isJsonInteger(rg) && isJsonInteger(rf)
						&& rg->num() >= 0 && rf->num() >= 0)
					{
						srcFrames.emplace_back(
							static_cast<size_t>(rg->num()),
							static_cast<size_t>(rf->num())
						);
					}
					const discord::json::Value * mapped = metaObj->get("mappedSourceFrames");
					if(mapped != nullptr && mapped->is_array())
					{
						for(const discord::json::Value & entry : mapped->arr())
						{
							if(entry.is_array() && entry.arr().size() == 2
								&& isJsonInteger(&entry.arr()[0])
								&& isJsonInteger(&entry.arr()[1])
								&& entry.arr()[0].num() >= 0
								&& entry.arr()[1].num() >= 0)
							{
								srcFrames.emplace_back(
									static_cast<size_t>(entry.arr()[0].num()),
									static_cast<size_t>(entry.arr()[1].num())
								);
							}
						}
					}
				}
				if(srcFrames.empty())
					srcAll = true;
				addAnimDep("source", srcAll, srcFrames, true);

				std::vector<FrameReference> guideFrames;
				if(metaObj != nullptr)
				{
					const discord::json::Value * rg = metaObj->get("referenceTargetGroup");
					const discord::json::Value * rf = metaObj->get("referenceTargetFrame");
					if(isJsonInteger(rg) && isJsonInteger(rf)
						&& rg->num() >= 0 && rf->num() >= 0)
					{
						guideFrames.emplace_back(
							static_cast<size_t>(rg->num()),
							static_cast<size_t>(rf->num())
						);
					}
				}
				addAnimDep("guide", guideFrames.empty(), guideFrames, false);
			}
		}
		else if(alg == "special.spellint")
		{
			addAnimDep("source", true, {}, true);
			addAnimDep("guide", true, {}, false);
		}
		else if(alg == "special.flagport")
		{
			std::vector<FrameReference> srcFrames;
			const auto srcIt = roleSources.find("source");
			if(srcIt != roleSources.end()
				&& srcIt->second->groupIndex
				&& srcIt->second->frameIndex)
			{
				srcFrames.emplace_back(
					*srcIt->second->groupIndex,
					*srcIt->second->frameIndex
				);
			}
			else
			{
				srcFrames.emplace_back(0, 0);
			}
			addAnimDep("source", false, srcFrames, true);
		}
		else if(HighResMvp::isSpecializedMappingAlgorithm(alg))
		{
			if(metaObj != nullptr)
			{
				const discord::json::Value * bgMode = metaObj->get("backgroundMode");
				if(bgMode != nullptr && bgMode->is_string()
					&& lowerAscii(bgMode->str()) == "target")
				{
					addAnimDep("background", true, {}, true);
				}
			}
		}
		else
		{
			for(const ManifestMappingOperation & op : mapping.operations)
			{
				if(op.type == "clean-background" && !op.input.empty())
					addAnimDep(op.input, true, {}, true);
			}
		}

		if(mappingPrimaryDepKey[mappingIndex].empty()
			&& !mappingAnimDeps[mappingIndex].empty())
		{
			mappingPrimaryDepKey[mappingIndex] = mappingAnimDeps[mappingIndex].front();
		}
		if(!mappingPrimaryDepKey[mappingIndex].empty())
		{
			mappingsByPrimaryKey[mappingPrimaryDepKey[mappingIndex]]
				.push_back(mappingIndex);
		}
	}

	// Preserve original order; when encountering a cached animation dependency,
	// pull forward subsequent mappings that depend on the same cache key.
	std::vector<size_t> executionOrder;
	executionOrder.reserve(activeMappings.size());
	std::vector<bool> scheduled(manifest.mappings.size(), false);
	for(const size_t mappingIndex : activeMappings)
	{
		if(scheduled[mappingIndex])
			continue;
		const std::string & primaryKey = mappingPrimaryDepKey[mappingIndex];
		if(primaryKey.empty())
		{
			scheduled[mappingIndex] = true;
			executionOrder.push_back(mappingIndex);
			continue;
		}
		const auto groupIt = mappingsByPrimaryKey.find(primaryKey);
		if(groupIt != mappingsByPrimaryKey.end())
		{
			for(const size_t groupedIndex : groupIt->second)
			{
				if(!scheduled[groupedIndex])
				{
					scheduled[groupedIndex] = true;
					executionOrder.push_back(groupedIndex);
				}
			}
		}
	}

	std::unordered_map<std::string, size_t> remainingAnimUses;
	for(const size_t mappingIndex : executionOrder)
	{
		for(const std::string & depKey : mappingAnimDeps[mappingIndex])
			++remainingAnimUses[depKey];
	}

	for(const size_t mappingIndex : executionOrder)
	{
		const ManifestMapping & mapping = manifest.mappings[mappingIndex];
		if(!mapping.generic || !mapping.enabled)
			continue;
		if(cancellation.isCancelled() || stopMappingsOnError)
			break;
		std::shared_ptr<void> depReleaseGuard;
		if(!mappingAnimDeps[mappingIndex].empty())
		{
			auto deps = mappingAnimDeps[mappingIndex];
			depReleaseGuard = std::shared_ptr<void>(
				nullptr,
				[
					deps = std::move(deps),
					&specializedAnimations,
					&specializedAnimationMutex,
					&remainingAnimUses,
					&specializedAnimCacheFiles,
					&specializedAnimCacheBytes,
					&reportCacheMetrics
				](void *)
				{
					bool evicted = false;
					{
						std::lock_guard lock(specializedAnimationMutex);
						for(const std::string & depKey : deps)
						{
							const auto useIt = remainingAnimUses.find(depKey);
							if(useIt == remainingAnimUses.end())
								continue;
							if(useIt->second > 0)
								--useIt->second;
							if(useIt->second == 0)
							{
								const auto cacheIt = specializedAnimations.find(depKey);
								if(cacheIt != specializedAnimations.end())
								{
									specializedAnimCacheFiles.fetch_sub(
										1,
										std::memory_order_relaxed
									);
									specializedAnimCacheBytes.fetch_sub(
										cacheIt->second.bytes,
										std::memory_order_relaxed
									);
									specializedAnimations.erase(cacheIt);
									evicted = true;
								}
							}
						}
					}
					if(evicted)
						reportCacheMetrics(true);
				}
			);
		}
		const auto markMappingFailure = [
			&mapping,
			&failedCategories
		]()
		{
			if(!mapping.target.category.empty())
				failedCategories.insert(mapping.target.category);
		};
		const auto markMappingDirty = [
			&mapping,
			&categoryDirty
		]()
		{
			if(!mapping.target.category.empty())
				categoryDirty[mapping.target.category] = true;
		};
		if(mapping.sources.empty())
		{
			{
				std::lock_guard lock(counterMutex);
				++failed;
			}
			markMappingFailure();
			events.report(GenerationEvent{
				GenerationEventKind::ERROR_MESSAGE,
				"Mapping",
				mapping.id,
				"Mapping has no source files.",
			});
			if(!manifest.execution.continueOnError)
				break;
			continue;
		}

		std::vector<const ResolvedAsset *> sources;
		auto sourcesByRole = std::make_shared<
			std::map<std::string, const ResolvedAsset *>
		>();
		for(const ManifestMappingSource & source : mapping.sources)
		{
			const auto asset = assetsById.find(
				std::pair{source.category, source.file}
			);
			if(asset == assetsById.end())
			{
				std::string sourceDescription;
				const auto category = categoriesById.find(source.category);
				if(category != categoriesById.end())
				{
					for(const ManifestInput & input : category->second->files)
					{
						if(input.id != source.file)
							continue;
						sourceDescription = " from '" + input.source.path + "'";
						if(input.source.entry)
							sourceDescription += " entry '" + *input.source.entry + "'";
						break;
					}
				}
				throw std::invalid_argument(
					"Mapping source '" + source.category + "/"
					+ source.file + "' was not discovered" + sourceDescription + "."
				);
			}
			sources.push_back(asset->second);
			(*sourcesByRole)[source.role] = asset->second;
		}

		const ResolvedAsset & firstSource = *sources.front();
		const ManifestCategory * algorithmCategory = nullptr;
		if(!mapping.target.category.empty())
		{
			const auto category = categoriesById.find(mapping.target.category);
			if(category != categoriesById.end())
				algorithmCategory = category->second;
		}
		if(algorithmCategory == nullptr)
			algorithmCategory = firstSource.category;
		const CategoryAlgorithm algorithm = algorithmCategory == nullptr
			? CategoryAlgorithm::INHERIT
			: algorithmCategory->algorithm;
		const PipelinePlan mappingPlan = makePipelinePlan(manifest, algorithm);
		const bool mappingTerrainTile =
			algorithm == CategoryAlgorithm::TERRAIN_SEAM_HD;
		const std::vector<int> scales =
			mapping.scales.empty() ? manifest.generation.scales : mapping.scales;
		const bool animationTarget = mappingTargetIsAnimation(mapping, firstSource);
		std::filesystem::path mappingOutputRoot = mappingContentRoot;
		const CategoryOutputContext * mappingOutputContext = nullptr;
		if(!mapping.target.category.empty())
		{
			const auto outputContext = categoryOutputs.find(
				mapping.target.category
			);
			if(outputContext != categoryOutputs.end())
			{
				mappingOutputRoot = outputContext->second.contentRoot;
				mappingOutputContext = &outputContext->second;
			}
		}

		std::vector<FrameReference> targetFrames;
		if(mapping.scope == "frame")
			targetFrames.emplace_back(
				*mapping.target.groupIndex,
				*mapping.target.frameIndex
			);
		else if(animationTarget)
		{
			HighResMvp::DefAnimation sourceAnimation;
			std::string error;
			if(firstSource.type != HighResMvp::ManifestInputType::ANIMATION
				|| !decodeAssetAnimation(
					firstSource,
					sourceAnimation,
					error
				))
			{
				{
					std::lock_guard lock(counterMutex);
					++failed;
				}
				markMappingFailure();
				events.report(GenerationEvent{
					GenerationEventKind::ERROR_MESSAGE,
					"Mapping",
					mapping.id,
					"Animation resource mapping requires an animation source: "
						+ error,
				});
				for(const int scale : scales)
				{
					reportCompletedUnit(
						mapping.id.empty()
							? mapping.target.resourceId
							: mapping.id,
						scale
					);
				}
				if(!manifest.execution.continueOnError)
					break;
				continue;
			}
			targetFrames = animationFrameOrder(sourceAnimation);
		}
		else
		{
			targetFrames.emplace_back(0, 0);
		}
		if(targetFrames.empty())
		{
			{
				std::lock_guard lock(counterMutex);
				++failed;
			}
			markMappingFailure();
			events.report(GenerationEvent{
				GenerationEventKind::ERROR_MESSAGE,
				"Mapping",
				mapping.id,
				"Mapping did not resolve any target frames.",
			});
			for(const int scale : scales)
			{
				reportCompletedUnit(
					mapping.id.empty()
						? mapping.target.resourceId
						: mapping.id,
					scale
				);
			}
			if(!manifest.execution.continueOnError)
				break;
			continue;
		}

		const auto loadSpecializedAnimation = [
			sourcesByRole,
			&specializedAnimations,
			&specializedAnimationMutex,
			&animFrameRequirements,
			&specializedAnimCacheFiles,
			&specializedAnimCacheBytes,
			&reportCacheMetrics
		](
			const std::string & role,
			HighResMvp::MappingAnimationPtr & animation,
			std::string & error
		)
		{
			const auto source = sourcesByRole->find(role);
			if(source == sourcesByRole->end())
			{
				error = "Specialized mapping source role '" + role
					+ "' is missing.";
				return false;
			}
			if(source->second->type != ManifestInputType::ANIMATION)
			{
				error = "Specialized mapping source role '" + role
					+ "' must be an animation.";
				return false;
			}
			const std::string & cacheKey = source->second->runtimeId;
			{
				std::lock_guard lock(specializedAnimationMutex);
				const auto cached = specializedAnimations.find(cacheKey);
				if(cached != specializedAnimations.end())
				{
					animation = cached->second.animation;
					return true;
				}
			}

			DefAnimation decoded;
			if(!decodeAssetAnimation(*source->second, decoded, error))
				return false;

			const AnimationFrameRequirement * frameReq = nullptr;
			const auto reqIt = animFrameRequirements.find(cacheKey);
			if(reqIt != animFrameRequirements.end()
				&& !reqIt->second.allFrames
				&& !reqIt->second.frames.empty())
			{
				frameReq = &reqIt->second;
			}

			auto decodedAnimation = std::make_shared<SpecializedAnimation>();
			int64_t animBytes = 0;
			for(const auto & [group, frames] : decoded.groups)
			{
				for(size_t frameIndex = 0; frameIndex < frames.size(); ++frameIndex)
				{
					const FrameReference frameRef{group, frameIndex};
					if(frameReq != nullptr && !frameReq->frames.contains(frameRef))
						continue;
					const DefFrame & frame = frames[frameIndex];
					MappingLayer layer;
					layer.role = role;
					layer.image.width = frame.width;
					layer.image.height = frame.height;
					layer.image.quantizationBits = 5;
					layer.image.pixels = frame.pixels;
					layer.paletteIndices = frame.paletteIndices;
					animBytes += static_cast<int64_t>(
						layer.image.pixels.size() + layer.paletteIndices.size()
					);
					decodedAnimation->emplace(
						frameRef,
						std::move(layer)
					);
				}
			}
			{
				std::lock_guard lock(specializedAnimationMutex);
				const auto existing = specializedAnimations.find(cacheKey);
				if(existing != specializedAnimations.end())
				{
					animation = existing->second.animation;
					return true;
				}
				specializedAnimations.emplace(
					cacheKey,
					CachedSpecializedAnimation{decodedAnimation, animBytes}
				);
				specializedAnimCacheFiles.fetch_add(1, std::memory_order_relaxed);
				specializedAnimCacheBytes.fetch_add(animBytes, std::memory_order_relaxed);
			}
			reportCacheMetrics(false);
			animation = std::move(decodedAnimation);
			return true;
		};
		const auto upscaleSpecialized = [
			&currentConfig,
			&context,
			&faceRestorerMutex,
			mappingPlan
		](
			const DecodedImage & source,
			DecodedImage & output,
			std::string & error
		)
		{
			if(currentConfig->seedVr2Backend == nullptr
				&& currentConfig->realEsrganBackend == nullptr)
			{
				error = "Specialized mapping requires an upscaling backend.";
				return false;
			}
			const bool useFaceRestoration =
				mappingPlan.reconstruct == "reconstruct.gfpgan";
			const bool useSeedVr2 =
				currentConfig->seedVr2Backend != nullptr
				&& (mappingPlan.upscale == "upscale.seedvr2"
					|| currentConfig->realEsrganBackend == nullptr);
			const std::string hash = hashImage(source);
			const std::string cacheKey = useSeedVr2
				? seedVr2CacheKey(
					currentConfig->model,
					4,
					currentConfig->seedVr2Backend->defaultSeed(),
					hash
				)
				: "realesrgan:" + wideToUtf8(currentConfig->model)
					+ (useFaceRestoration ? ":gfpgan:" : ":")
					+ hash;
			bool claimed = false;
			struct ClaimGuard
			{
				ImageMemoryCache * cache = nullptr;
				std::string key;
				bool active = false;
				~ClaimGuard()
				{
					if(active && cache != nullptr)
						cache->finishClaim(key, std::nullopt);
				}
			} claimGuard;
			if(currentConfig->cache)
			{
				const auto cached = currentConfig->cache->getOrClaim(
					cacheKey,
					claimed,
					[&context]()
					{
						return context.cancellation.isCancelled();
					}
				);
				if(cached)
				{
					output = *cached;
					return true;
				}
				if(claimed)
				{
					claimGuard.cache = currentConfig->cache.get();
					claimGuard.key = cacheKey;
					claimGuard.active = true;
				}
				else if(context.cancellation.isCancelled())
				{
					error = "Specialized mapping was cancelled.";
					return false;
				}
			}
			bool cancelled = false;
			bool completed = false;
			bool restoreRealEsrganAlpha = false;
			if(useSeedVr2)
			{
				const SeedVr2BackendStatus status =
					currentConfig->seedVr2Backend->upscale(
						source,
						output,
						4,
						error,
						context.cancellation
					);
				cancelled = status == SeedVr2BackendStatus::CANCELLED;
				completed = status == SeedVr2BackendStatus::COMPLETED;
			}
			else
			{
				for(size_t offset = 3; offset < source.pixels.size(); offset += 4)
				{
					if(source.pixels[offset] < 255)
					{
						restoreRealEsrganAlpha = true;
						break;
					}
				}
				DecodedImage bledSource;
				const DecodedImage * upscaleInput = &source;
				if(restoreRealEsrganAlpha)
				{
					bledSource = source;
					HighResMvp::bleedTransparentColorsForOpaqueInference(bledSource);
					upscaleInput = &bledSource;
				}
				const RealEsrganBackendStatus status =
					currentConfig->realEsrganBackend->upscale(
						*upscaleInput,
						output,
						error,
						context.cancellation
					);
				cancelled = status == RealEsrganBackendStatus::CANCELLED;
				completed = status == RealEsrganBackendStatus::COMPLETED;
			}
			if(cancelled)
			{
				error = "Specialized mapping was cancelled.";
				return false;
			}
			if(!completed)
				return false;
			if(output.width != source.width * 4
				|| output.height != source.height * 4
				|| output.pixels.size()
					!= static_cast<size_t>(output.width) * output.height * 4)
			{
				error = "The selected upscaler returned invalid X4 dimensions.";
				return false;
			}
			if(restoreRealEsrganAlpha)
			{
				std::vector<unsigned char> alpha;
				if(!HighResMvp::resizeAlphaXbrz(
					source,
					output.width,
					output.height,
					alpha,
					error
				))
				{
					return false;
				}
				for(size_t pixel = 0; pixel < alpha.size(); ++pixel)
				{
					const unsigned char a = alpha[pixel];
					output.pixels[pixel * 4 + 3] = a;
					if(a == 0)
					{
						output.pixels[pixel * 4 + 0] = 0;
						output.pixels[pixel * 4 + 1] = 0;
						output.pixels[pixel * 4 + 2] = 0;
					}
				}
			}
#if defined(HIGHRES_REALESRGAN_HAS_GFPGAN)
			if(useFaceRestoration
				&& currentConfig->faceRestorer != nullptr
				&& currentConfig->faceRestorer->isReady())
			{
				QImage sourceImage(
					output.pixels.data(),
					static_cast<int>(output.width),
					static_cast<int>(output.height),
					static_cast<int>(output.width * 4),
					QImage::Format_RGBA8888
				);
				sourceImage = sourceImage.copy();
				if(!sourceImage.isNull())
				{
					QString restoreError;
					GFPGANFaceRestorer::RestoreResult result;
					{
						std::lock_guard lock(faceRestorerMutex);
						result = currentConfig->faceRestorer->restore(
							sourceImage,
							restoreError,
							[&context]()
							{
								return context.cancellation.isCancelled();
							}
						);
					}
					if(context.cancellation.isCancelled())
					{
						error = "Specialized mapping was cancelled.";
						return false;
					}
					if(result.applied && !result.image.isNull())
					{
						const QImage restored =
							result.image.convertToFormat(QImage::Format_RGBA8888);
						if(!restored.isNull()
							&& restored.width() == static_cast<int>(output.width)
							&& restored.height() == static_cast<int>(output.height))
						{
							for(uint32_t y = 0; y < output.height; ++y)
							{
								const unsigned char * restoredRow =
									restored.constScanLine(static_cast<int>(y));
								unsigned char * targetRow = output.pixels.data()
									+ static_cast<size_t>(y) * output.width * 4;
								for(uint32_t x = 0; x < output.width; ++x)
								{
									targetRow[x * 4 + 0] = restoredRow[x * 4 + 0];
									targetRow[x * 4 + 1] = restoredRow[x * 4 + 1];
									targetRow[x * 4 + 2] = restoredRow[x * 4 + 2];
								}
							}
						}
					}
				}
			}
#endif
			if(claimGuard.active)
			{
				claimGuard.active = false;
				currentConfig->cache->finishClaim(cacheKey, output);
			}
			else if(currentConfig->cache)
			{
				currentConfig->cache->put(cacheKey, output);
			}
			return true;
		};

		const std::string mappingProgressId =
			mapping.id.empty() ? mapping.target.resourceId : mapping.id;
		size_t processedScales = 0;
		for(const int scale : scales)
		{
			if(cancellation.isCancelled())
				break;
			const std::filesystem::path animationRoot =
				mappingOutputRoot / animationScaleRoot(scale);
			const std::filesystem::path animationBase = animationResourceBase(
				HighResMvp::pathFromUtf8(mapping.target.resourceId)
			);
			const std::string animationKey =
				mapping.target.resourceId + "#" + std::to_string(scale);
			MappingAnimationOutput * animationOutput = nullptr;
			const std::filesystem::path mappingLayout =
				animationRoot / (animationBase.generic_wstring() + L".JSON");
			const bool fullAnimationTarget = animationTarget
				&& fullAnimationLayouts.contains(
					normalizedOutputPath(mappingLayout)
				);
			if(animationTarget && !fullAnimationTarget)
			{
				auto & output = mappingAnimations[animationKey];
				if(output.layout.empty())
				{
					output.layout = mappingLayout;
					output.basepath = animationBase.parent_path();
					output.defFile = HighResMvp::pathFromUtf8(
						mapping.target.resourceId
					);
					output.category = mapping.target.category;
					output.outputContext = mappingOutputContext;
					registerOutput(mapping.target.category, output.layout);
				}
				animationOutput = &output;
			}

			bool mappingFailed = false;
			size_t completedTargets = 0;
			for(const FrameReference & targetFrame : targetFrames)
			{
				if(cancellation.isCancelled() || stopMappingsOnError)
					break;

				const std::filesystem::path output = mappingTargetOutputPath(
					mapping,
					mappingOutputRoot,
					animationTarget,
					scale,
					targetFrame
				);
				const std::string outputKey = normalizedOutputPath(output);
				if(!fullAnimationTarget)
					registerOutput(mapping.target.category, output);

				const bool mappingOutputExists =
					std::filesystem::is_regular_file(output)
					|| (mappingOutputContext != nullptr
						&& archiveEntryAt(
							mappingOutputContext->archiveEntries,
							mappingOutputContext->stageDirectory,
							output
						) != nullptr);
				if(manifest.output.resume
					&& !overrides.force
					&& !manifest.output.overwrite
					&& mappingOutputExists)
				{
					++skipped;
					handledMappedOutputs.insert(outputKey);
					GenerationEvent event{
						GenerationEventKind::SKIPPED,
						"Resume",
						mapping.id.empty()
							? mapping.target.resourceId
							: mapping.id,
						"outputExists",
						0,
						0,
						scale,
						std::nullopt,
						pathToUtf8(output),
						0,
						0,
						fileBytes(output),
					};
					event.sourcePath =
						firstSource.definition->source.originPath;
					event.resourcePath = mapping.target.resourceId;
					event.category = mapping.target.category;
					event.sourceArchive =
						firstSource.definition->source.originPath;
					event.sourceEntry =
						firstSource.definition->source.originEntry;
					event.resourceType = mapping.target.kind.empty()
						? "image"
						: mapping.target.kind;
					events.report(event);
					if(animationOutput)
					{
						animationOutput->frames[targetFrame.first][targetFrame.second] =
							output;
					}
					reportCompletedUnit(mappingProgressId, scale);
					++completedTargets;
					continue;
				}

				std::vector<HighResMvp::MappingLayer> layers;
				auto sourceFramesByRole =
					std::make_shared<std::map<std::string, FrameReference>>();
				for(size_t sourceIndex = 0; sourceIndex < sources.size(); ++sourceIndex)
				{
					const ResolvedAsset & sourceAsset = *sources[sourceIndex];
					const ManifestMappingSource & source = mapping.sources[sourceIndex];
					std::optional<FrameReference> sourceFrame;
					if(source.groupIndex && source.frameIndex)
					{
						sourceFrame = FrameReference{
							*source.groupIndex,
							*source.frameIndex,
						};
					}
					else if(sourceAsset.type == HighResMvp::ManifestInputType::ANIMATION)
					{
						sourceFrame = targetFrame;
					}
					if(sourceFrame)
						(*sourceFramesByRole)[source.role] = *sourceFrame;

					HighResMvp::DecodedImage sourceImage;
					std::string error;
					if(!loadAssetFrame(
						sourceAsset,
						sourceFrame,
						sourceImage,
						error
					))
					{
						{
							std::lock_guard lock(counterMutex);
							++failed;
						}
						markMappingFailure();
						events.report(GenerationEvent{
							GenerationEventKind::ERROR_MESSAGE,
							"Mapping",
							mapping.id,
							error,
						});
						mappingFailed = true;
						break;
					}
					layers.push_back(HighResMvp::MappingLayer{
						source.role,
						std::move(sourceImage),
					});
				}
				if(mappingFailed)
					break;

				const auto loadGeneratedSource = [
					sourcesByRole,
					sourceFramesByRole,
					mappingPtr = &mapping,
					scale,
					&ensureGeneratedSourcesIndexed,
					&generatedSourcesByRelativePath,
					&pendingOverwriteRelativePaths,
					&loadedGeneratedPacks,
					&generatedPackMutex,
					&reusedGeneratedSourceCount,
					&loadedGeneratedPackFiles,
					&loadedGeneratedPackBytes,
					&reportCacheMetrics
				](
					const std::string & role,
					int & loadedScale,
					DecodedImage & loadedOutput,
					std::string & loadError
				) -> bool
				{
					const auto sourceIt = sourcesByRole->find(role);
					if(sourceIt == sourcesByRole->end()
						|| sourceIt->second == nullptr
						|| (sourceIt->second->type != ManifestInputType::IMAGE
							&& sourceIt->second->type != ManifestInputType::ANIMATION))
					{
						return false;
					}
					const ResolvedAsset & sourceAsset = *sourceIt->second;
					const bool isAnimationSource =
						sourceAsset.type == ManifestInputType::ANIMATION;
					FrameReference animationFrame{0, 0};
					if(isAnimationSource)
					{
						if(const auto frameIt = sourceFramesByRole->find(role);
							frameIt != sourceFramesByRole->end())
						{
							animationFrame = frameIt->second;
						}
					}
					{
						std::lock_guard lock(generatedPackMutex);
						ensureGeneratedSourcesIndexed();
					}
					if(generatedSourcesByRelativePath.empty())
						return false;

					std::string metadataSourceResource;
					if(!mappingPtr->metadataJson.empty())
					{
						discord::json::Parser parser;
						discord::json::Value meta;
						if(parser.parse(mappingPtr->metadataJson, meta)
							&& meta.is_object())
						{
							if(const discord::json::Value * res =
								meta.get("sourceResource");
								res != nullptr && res->is_string())
							{
								metadataSourceResource = res->str();
							}
						}
					}

					const std::array<int, 4> scaleOrder{4, 3, 2, 1};
					for(const int candidateScale : scaleOrder)
					{
						if(candidateScale < scale)
							continue;

						std::vector<std::string> candidates;
						const auto addCandidate = [&candidates](std::string path)
						{
							std::replace(path.begin(), path.end(), '\\', '/');
							while(!path.empty() && path.front() == '/')
								path.erase(path.begin());
							path = lowerAscii(path);
							if(path.empty())
								return;
							if(std::find(candidates.begin(), candidates.end(), path)
								== candidates.end())
							{
								candidates.push_back(std::move(path));
							}
						};
						if(isAnimationSource)
						{
							const std::filesystem::path scaleRoot =
								animationScaleRoot(candidateScale);
							const std::wstring paddedFrame = animationFrameName(
								animationFrame.first,
								animationFrame.second
							);
							const std::string unpaddedFrame =
								std::to_string(animationFrame.first)
								+ "_"
								+ std::to_string(animationFrame.second)
								+ ".png";
							const auto addAnimationBase = [&](
								const std::filesystem::path & basePath
							)
							{
								if(basePath.empty())
									return;
								addCandidate(pathToUtf8(
									scaleRoot / basePath / paddedFrame
								));
								addCandidate(pathToUtf8(
									scaleRoot / basePath / unpaddedFrame
								));
							};
							if(sourceAsset.definition != nullptr
								&& !sourceAsset.definition->output.empty())
							{
								try
								{
									addAnimationBase(animationResourceBase(
										checkedRelativeOutput(
											replaceScaleToken(
												sourceAsset.definition->output,
												candidateScale
											)
										)
									));
								}
								catch(const std::invalid_argument &)
								{
									// Ignore non-relative custom outputs when scanning generated packs.
								}
							}
							if(!metadataSourceResource.empty())
							{
								addAnimationBase(animationResourceBase(
									HighResMvp::pathFromUtf8(metadataSourceResource)
								));
							}
							addAnimationBase(animationResourceBase(
								sourceAsset.resourcePath
							));
							const std::string stem = lowerAscii(
								pathToUtf8(sourceAsset.resourcePath.stem())
							);
							if(!stem.empty())
							{
								addAnimationBase(HighResMvp::pathFromUtf8(stem));
							}
						}
						else
						{
							if(sourceAsset.definition != nullptr
								&& !sourceAsset.definition->output.empty())
							{
								try
								{
									addCandidate(pathToUtf8(checkedRelativeOutput(
										replaceScaleToken(
											sourceAsset.definition->output,
											candidateScale
										)
									)));
								}
								catch(const std::invalid_argument &)
								{
									// Ignore non-relative custom outputs when scanning generated packs.
								}
							}
							if(!metadataSourceResource.empty())
							{
								addCandidate(pathToUtf8(imageOutputFile(
									HighResMvp::pathFromUtf8(metadataSourceResource),
									candidateScale
								)));
							}
							addCandidate(pathToUtf8(imageOutputFile(
								sourceAsset.resourcePath,
								candidateScale
							)));
							const std::string stem =
								lowerAscii(pathToUtf8(sourceAsset.resourcePath.stem()));
							if(!stem.empty())
							{
								const std::string scalePrefix =
									std::to_string(candidateScale) + "x/";
								addCandidate("data" + scalePrefix + stem + ".png");
								addCandidate("sprites" + scalePrefix + stem + ".png");
							}
						}

						for(const std::string & candidateKey : candidates)
						{
							if(pendingOverwriteRelativePaths.contains(candidateKey))
								continue;
							const auto found =
								generatedSourcesByRelativePath.find(candidateKey);
							if(found == generatedSourcesByRelativePath.end())
								continue;

							const GeneratedImageLocation & location = found->second;
							DecodedImage decoded;
							std::string decodeError;
							bool decodedOk = false;
							if(location.zipEntry.empty())
							{
								decodedOk = HighResMvp::decodeImage(
									location.path,
									decoded,
									decodeError
								);
							}
							else
							{
								const std::string packKey =
									normalizedOutputPath(location.path);
								const std::vector<unsigned char> * entryBytes = nullptr;
								{
									std::lock_guard lock(generatedPackMutex);
									auto packIt = loadedGeneratedPacks.find(packKey);
									if(packIt == loadedGeneratedPacks.end())
									{
										HighResMvp::ZipArchiveEntries entries;
										std::string zipError;
										if(HighResMvp::readZipArchive(
											location.path,
											entries,
											zipError
										))
										{
											int64_t packBytes = 0;
											for(const auto & [entryKey, entryData] : entries)
											{
												(void)entryKey;
												packBytes += static_cast<int64_t>(entryData.size());
											}
											const int64_t packFiles = static_cast<int64_t>(entries.size());
											packIt = loadedGeneratedPacks.emplace(
												packKey,
												std::move(entries)
											).first;
											loadedGeneratedPackFiles.fetch_add(
												packFiles,
												std::memory_order_relaxed
											);
											loadedGeneratedPackBytes.fetch_add(
												packBytes,
												std::memory_order_relaxed
											);
											reportCacheMetrics(false);
										}
									}
									if(packIt != loadedGeneratedPacks.end())
									{
										const auto entryIt =
											packIt->second.find(location.zipEntry);
										if(entryIt != packIt->second.end())
											entryBytes = &entryIt->second;
									}
								}
								if(entryBytes != nullptr)
								{
									decodedOk = HighResMvp::decodeImageFromMemory(
										*entryBytes,
										decoded,
										decodeError
									);
								}
							}
							if(decodedOk)
							{
								loadedScale = candidateScale;
								loadedOutput = std::move(decoded);
								reusedGeneratedSourceCount.fetch_add(
									1,
									std::memory_order_relaxed
								);
								return true;
							}
							if(!decodeError.empty())
								loadError = decodeError;
						}
					}
					return false;
				};

				struct MappingTaskOutcome
				{
					bool precomposed = false;
					bool mapped = false;
					bool outputChanged = false;
					std::string errorStage;
					std::string error;
					std::optional<GenerationEvent> generatedEvent;
				};
				auto outcome = std::make_shared<MappingTaskOutcome>();
				const bool specialized = HighResMvp::isSpecializedMappingAlgorithm(
					mapping.processing.algorithm
				);
				const bool precomposed =
					mapping.processing.algorithm == "precomposed"
					|| specialized;
				outcome->precomposed = precomposed;
				const std::string sourceOriginPath =
					firstSource.definition->source.originPath;
				const std::string sourceOriginEntry =
					firstSource.definition->source.originEntry;
				const std::string targetCategory = mapping.target.category;
				const std::string targetResourceId = mapping.target.resourceId;
				const std::string targetKind = mapping.target.kind.empty()
					? "image"
					: mapping.target.kind;
				const std::string mappingId = mapping.id;
				const std::string requestId = mapping.id.empty()
					? targetResourceId
					: mapping.id;
				auto taskLayers = std::make_shared<std::vector<HighResMvp::MappingLayer>>(
					std::move(layers)
				);

				assetTasks.enqueue(
					mappingProgressId,
					[
						outcome,
						mappingPtr = &mapping,
						taskLayers,
						specialized,
						precomposed,
						scale,
						output,
						mappingPlan,
						mappingTerrainTile,
						requestId,
						targetResourceId,
						targetCategory,
						sourceOriginPath,
						sourceOriginEntry,
						targetKind,
						upscaleSpecialized,
						loadSpecializedAnimation,
						loadGeneratedSource,
						&manifest,
						&runAsset
					]()
					{
						HighResMvp::DecodedImage mappedImage;
						std::string error;
						const HighResMvp::MappingExecutionContext genericContext{
							scale,
							mappingPlan.upscale == "upscale.none"
								? HighResMvp::MappingUpscaler{}
								: HighResMvp::MappingUpscaler{upscaleSpecialized},
							loadSpecializedAnimation,
							loadGeneratedSource,
						};
						const bool mappingProcessed = specialized
							? HighResMvp::processSpecializedMapping(
								*mappingPtr,
								std::move(*taskLayers),
								HighResMvp::SpecializedMappingContext{
									scale,
									mappingPtr->metadataJson,
									upscaleSpecialized,
									loadSpecializedAnimation,
									loadGeneratedSource,
								},
								mappedImage,
								error
							)
							: HighResMvp::processMappingLayers(
								*mappingPtr,
								std::move(*taskLayers),
								mappedImage,
								error,
								scale,
								&genericContext
							);
						if(!mappingProcessed)
						{
							outcome->errorStage = "Mapping";
							outcome->error = std::move(error);
							outcome->mapped = false;
							return false;
						}

						const int mappedQuantizationBits =
							quantizationBits(
								manifest,
								mappedImage.quantizationBits,
								mappingPlan.upscale == "upscale.seedvr2"
							);
						auto mappedSource = std::make_shared<DecodedImage>(
							std::move(mappedImage)
						);
						if(precomposed)
						{
							const auto copyStarted = std::chrono::steady_clock::now();
							if(!HighResMvp::writePngFile(
								output,
								mappedSource->pixels,
								mappedSource->width,
								mappedSource->height,
								mappedQuantizationBits,
								error
							))
							{
								outcome->errorStage = "Commit";
								outcome->error = std::move(error);
								outcome->mapped = false;
								return false;
							}
							GenerationEvent event{
								GenerationEventKind::RESOURCE_GENERATED,
								"Commit",
								requestId,
								{},
								1,
								1,
								scale,
								std::nullopt,
								pathToUtf8(output),
								0,
								static_cast<int64_t>(mappedSource->pixels.size()),
								fileBytes(output),
							};
							event.contentHash = hashImage(*mappedSource);
							event.commitUs =
								std::chrono::duration_cast<std::chrono::microseconds>(
									std::chrono::steady_clock::now() - copyStarted
								).count();
							event.sourcePath = sourceOriginPath;
							event.resourcePath = targetResourceId;
							event.category = targetCategory;
							event.sourceArchive = sourceOriginPath;
							event.sourceEntry = sourceOriginEntry;
							event.resourceType = targetKind;
							outcome->generatedEvent = std::move(event);
							outcome->mapped = true;
							outcome->outputChanged = true;
							return true;
						}

						const bool mapped = runAsset(
							{},
							mappedSource,
							output,
							scale,
							mappedQuantizationBits,
							requestId,
							targetResourceId,
							targetCategory,
							sourceOriginPath,
							sourceOriginEntry,
							targetKind,
							mappingPlan,
							mappingTerrainTile,
							nullptr,
							0
						);
						outcome->mapped = mapped;
						outcome->outputChanged = mapped;
						return mapped;
					},
					[
						depReleaseGuard,
						outcome,
						output,
						outputKey,
						mappingId,
						mappingProgressId,
						targetCategory,
						scale,
						targetFrame,
						animationOutput,
						&manifest,
						&events,
						&generated,
						&failed,
						&counterMutex,
						&failedCategories,
						&categoryDirty,
						&handledMappedOutputs,
						&failedMappedOutputs,
						&changedMappedOutputs,
						&reportCompletedUnit,
						&stopMappingsOnError
					](bool)
					{
						if(!outcome->errorStage.empty())
						{
							{
								std::lock_guard lock(counterMutex);
								++failed;
							}
							if(!targetCategory.empty())
								failedCategories.insert(targetCategory);
							events.report(GenerationEvent{
								GenerationEventKind::ERROR_MESSAGE,
								outcome->errorStage,
								mappingId,
								outcome->error,
							});
						}
						else if(outcome->generatedEvent.has_value())
						{
							{
								std::lock_guard lock(counterMutex);
								++generated;
							}
							events.report(*outcome->generatedEvent);
						}

						handledMappedOutputs.insert(outputKey);
						if(!outcome->mapped)
						{
							failedMappedOutputs.insert(outputKey);
							if(!targetCategory.empty())
								failedCategories.insert(targetCategory);
							if(!manifest.execution.continueOnError)
								stopMappingsOnError = true;
						}
						if(outcome->outputChanged)
						{
							changedMappedOutputs.insert(outputKey);
							if(!targetCategory.empty())
								categoryDirty[targetCategory] = true;
						}
						if(animationOutput)
						{
							animationOutput->frames[targetFrame.first][targetFrame.second] =
								output;
							animationOutput->changed =
								animationOutput->changed || outcome->outputChanged;
						}
						reportCompletedUnit(mappingProgressId, scale);
					}
				);
				++completedTargets;
			}

			while(
				!cancellation.isCancelled()
				&& completedTargets < targetFrames.size()
			)
			{
				const std::string skippedKey = normalizedOutputPath(
					mappingTargetOutputPath(
						mapping,
						mappingOutputRoot,
						animationTarget,
						scale,
						targetFrames[completedTargets]
					)
				);
				handledMappedOutputs.insert(skippedKey);
				failedMappedOutputs.insert(skippedKey);
				reportCompletedUnit(mappingProgressId, scale);
				++completedTargets;
			}
			++processedScales;
			if((mappingFailed || stopMappingsOnError) && !manifest.execution.continueOnError)
				break;
		}
		while(
			!cancellation.isCancelled()
			&& processedScales < scales.size()
		)
		{
			for(size_t frame = 0; frame < targetFrames.size(); ++frame)
			{
				const std::string skippedKey = normalizedOutputPath(
					mappingTargetOutputPath(
						mapping,
						mappingOutputRoot,
						animationTarget,
						scales[processedScales],
						targetFrames[frame]
					)
				);
				handledMappedOutputs.insert(skippedKey);
				failedMappedOutputs.insert(skippedKey);
				reportCompletedUnit(
					mappingProgressId,
					scales[processedScales]
				);
			}
			++processedScales;
		}
		if(cancellation.isCancelled() || stopMappingsOnError)
			break;
	}
	assetTasks.drain();
	// Decoded mapping sources are not needed during category generation and packing.
	specializedAnimations.clear();
	specializedAnimCacheFiles.store(0, std::memory_order_relaxed);
	specializedAnimCacheBytes.store(0, std::memory_order_relaxed);
	mappingAssets.clear();
	assetsById.clear();
	loadedGeneratedPacks.clear();
	loadedGeneratedPackFiles.store(0, std::memory_order_relaxed);
	loadedGeneratedPackBytes.store(0, std::memory_order_relaxed);
	generatedSourcesByRelativePath.clear();
	reportCacheMetrics(true);
	const size_t reusedCount =
		reusedGeneratedSourceCount.load(std::memory_order_relaxed);
	if(reusedCount > 0)
	{
		events.report(GenerationEvent{
			GenerationEventKind::LOG,
			"Mapping",
			{},
			"Reused generated HD source for "
				+ std::to_string(reusedCount)
				+ " mapping output(s).",
		});
	}

	if(manifest.generation.animations.writeLayouts)
	{
		for(const auto & [key, output] : mappingAnimations)
		{
			(void)key;
			const std::string layout = sparseAnimationLayoutContent(
				output.layout,
				output.basepath,
				output.defFile,
				output.frames
			);
			if(!overrides.force
				&& !manifest.output.overwrite
				&& manifest.output.resume
				&& !output.changed
				&& packagedFileMatches(
					output.layout,
					layout,
					output.outputContext == nullptr
						? noStageDirectory
						: output.outputContext->stageDirectory,
					output.outputContext == nullptr
						? noArchiveEntries
						: output.outputContext->archiveEntries
				))
			{
				continue;
			}
			writeTextFile(output.layout, layout);
			if(!output.category.empty())
				categoryDirty[output.category] = true;
		}
	}
	};

	struct PendingAnimationLayout
	{
		std::filesystem::path layoutPath;
		std::filesystem::path basePath;
		std::filesystem::path resourcePath;
		std::map<size_t, std::vector<std::filesystem::path>> frameFiles;
		std::shared_ptr<std::atomic_bool> changed;
		std::shared_ptr<std::atomic_bool> failed;
		const CategoryOutputContext * outputContext = nullptr;
	};

	struct PendingRefineTask
	{
		std::string categoryId;
		std::filesystem::path outputPath;
		std::filesystem::path packPath;
		std::string archiveEntryKey;
		ManifestRefine refine;
		std::string assetId;
		std::string resourcePath;
		int scale = 1;
	};

	const auto makeArchiveEntryKey = [](
		const std::filesystem::path & output,
		const std::filesystem::path & stageDirectory
	) -> std::string
	{
		if(stageDirectory.empty())
			return {};
		std::error_code ec;
		const std::filesystem::path relative =
			std::filesystem::relative(output, stageDirectory, ec).lexically_normal();
		if(ec || relative.empty() || relative.native().starts_with(L".."))
			return {};
		return pathToUtf8(relative);
	};

	std::vector<PendingRefineTask> pendingRefineTasks;

	const auto packCategory = [&](const ManifestCategory & category)
	{
		const auto outputContext = categoryOutputs.find(category.id);
		if(outputContext == categoryOutputs.end())
			return;
		const std::filesystem::path & stageDirectory =
			outputContext->second.stageDirectory;
		const std::filesystem::path & packPath =
			outputContext->second.packPath;

		const auto expectedOutputs =
			categoryExpectedOutputs.find(category.id);
		const bool stagedChanges = expectedOutputs
				!= categoryExpectedOutputs.end()
			&& stageOutputsDifferFromArchive(
				stageDirectory,
				outputContext->second.archiveEntries,
				expectedOutputs->second
			);
		bool packSafeToCleanStage = false;
		if(failedCategories.contains(category.id))
		{
			events.report(GenerationEvent{
				GenerationEventKind::WARNING,
				"Pack",
				category.id,
				"Pack was not updated because one or more resources failed.",
			});
		}
		else if(!categoryDirty[category.id]
			&& !stagedChanges
			&& std::filesystem::is_regular_file(packPath))
		{
			if(isSubmodArchivePath(category.pack->path))
				writeSubmodModJson(
					outputDirectory,
					packPath,
					category,
					manifest.output.mod
				);
			events.report(GenerationEvent{
				GenerationEventKind::LOG,
				"Pack",
				category.id,
				"Pack is unchanged.",
			});
			packSafeToCleanStage = true;
		}
		else
		{
			const auto packStarted = std::chrono::steady_clock::now();
			std::map<std::string, std::vector<unsigned char>> merged;
			HighResMvp::ZipArchiveTimestamps mergedTimestamps =
				outputContext->second.archiveTimestamps;
			for(const auto & [path, bytes] :
				outputContext->second.archiveEntries)
			{
				merged.emplace(path, bytes);
			}
			const auto eraseMergedKey = [&](const std::string & normalizedKey)
			{
				for(auto it = merged.begin(); it != merged.end();)
				{
					if(lowerAscii(it->first) == normalizedKey)
					{
						mergedTimestamps.erase(it->first);
						it = merged.erase(it);
					}
					else
					{
						++it;
					}
				}
			};
			std::vector<std::string> missing;
			int64_t sourceBytes = 0;
			std::set<std::string> stagedKeys;
			// Merge pre-existing staged files so resuming a partially generated category preserves prior outputs.
			for(const std::filesystem::path & stagedPath :
				collectStagedFiles(stageDirectory))
			{
				if(cancellation.isCancelled())
					break;
				std::error_code relativeError;
				const std::filesystem::path relative =
					std::filesystem::relative(
						stagedPath,
						stageDirectory,
						relativeError
					).lexically_normal();
				if(relativeError
					|| relative.empty()
					|| relative.native().starts_with(L".."))
				{
					continue;
				}
				std::ifstream input(stagedPath, std::ios::binary);
				std::vector<unsigned char> bytes{
					std::istreambuf_iterator<char>(input),
					std::istreambuf_iterator<char>(),
				};
				if(!input.eof() && !input.good())
				{
					missing.push_back(pathToUtf8(stagedPath));
					continue;
				}
				const std::string outputKey = pathToUtf8(relative);
				const std::string normalizedKey = lowerAscii(outputKey);
				sourceBytes += static_cast<int64_t>(bytes.size());
				stagedKeys.insert(normalizedKey);
				eraseMergedKey(normalizedKey);
				merged[outputKey] = std::move(bytes);
				mergedTimestamps[outputKey] = zipDosTimestampFromFile(stagedPath);
			}
			for(const std::string & expected :
				categoryExpectedOutputs[category.id])
			{
				if(cancellation.isCancelled())
					break;
				const std::filesystem::path expectedPath =
					HighResMvp::pathFromUtf8(expected);
				std::error_code relativeError;
				const std::filesystem::path relative =
					std::filesystem::relative(
						expectedPath,
						stageDirectory,
						relativeError
					).lexically_normal();
				if(relativeError
					|| relative.empty()
					|| relative.native().starts_with(L".."))
				{
					missing.push_back(expected);
					continue;
				}

				const std::string outputKey = pathToUtf8(relative);
				const std::string normalizedKey = lowerAscii(outputKey);
				if(stagedKeys.contains(normalizedKey))
					continue;

				std::vector<unsigned char> bytes;
				ZipDosTimestamp entryTimestamp;
				if(std::filesystem::is_regular_file(expectedPath))
				{
					std::ifstream input(expectedPath, std::ios::binary);
					bytes.assign(
						std::istreambuf_iterator<char>(input),
						std::istreambuf_iterator<char>()
					);
					if(!input.eof() && !input.good())
					{
						missing.push_back(expected);
						continue;
					}
					entryTimestamp = zipDosTimestampFromFile(expectedPath);
				}
				else
				{
					const auto archived = findArchiveEntry(
						outputContext->second.archiveEntries,
						stageDirectory,
						expectedPath
					);
					if(archived == outputContext->second.archiveEntries.end())
					{
						missing.push_back(expected);
						continue;
					}
					bytes = archived->second;
					const auto archivedTimestamp =
						outputContext->second.archiveTimestamps.find(archived->first);
					entryTimestamp =
						archivedTimestamp != outputContext->second.archiveTimestamps.end()
							? archivedTimestamp->second
							: currentZipDosTimestamp();
				}
				sourceBytes += static_cast<int64_t>(bytes.size());
				eraseMergedKey(normalizedKey);
				merged[outputKey] = std::move(bytes);
				mergedTimestamps[outputKey] = entryTimestamp;
			}
			events.report(GenerationEvent{
				GenerationEventKind::LOG,
				"Pack",
				category.id,
				"Packing "
					+ std::to_string(merged.size())
					+ " entries.",
			});
			if(cancellation.isCancelled())
			{
				outputContext->second.archiveEntries.clear();
				return;
			}
			if(!missing.empty())
			{
				++failed;
				std::string missingMessage =
					"Pack was not updated because expected output files are missing:";
				for(size_t index = 0; index < std::min<size_t>(missing.size(), 5); ++index)
				{
					missingMessage += " ";
					missingMessage += missing[index];
				}
				if(missing.size() > 5)
					missingMessage += " ...";
				events.report(GenerationEvent{
					GenerationEventKind::ERROR_MESSAGE,
					"Pack",
					category.id,
					std::move(missingMessage),
				});
			}
			else if(merged.empty())
			{
				events.report(GenerationEvent{
					GenerationEventKind::WARNING,
					"Pack",
					category.id,
					"Pack was not updated because it has no generated entries.",
				});
			}
			else
			{
				const ZipDosTimestamp fallbackTimestamp = currentZipDosTimestamp();
				std::vector<ZipEntry> entries;
				entries.reserve(merged.size());
				for(auto & [path, bytes] : merged)
				{
					const auto foundTimestamp = mergedTimestamps.find(path);
					const ZipDosTimestamp timestamp =
						foundTimestamp != mergedTimestamps.end()
							? foundTimestamp->second
							: fallbackTimestamp;
					entries.push_back(ZipEntry{
						path,
						std::move(bytes),
						timestamp.dosTime,
						timestamp.dosDate,
					});
				}
				std::string zipError;
				if(!writeDeterministicZip(
					packPath,
					std::move(entries),
					zipError,
					[&cancellation]()
					{
						return cancellation.isCancelled();
					}
				))
				{
					if(cancellation.isCancelled())
					{
						outputContext->second.archiveEntries.clear();
						return;
					}
					++failed;
					events.report(GenerationEvent{
						GenerationEventKind::ERROR_MESSAGE,
						"Pack",
						category.id,
						"Failed to write pack "
							+ category.pack->path
							+ ": "
							+ zipError,
					});
				}
				else
				{
					packSafeToCleanStage = true;
					if(isSubmodArchivePath(category.pack->path))
						writeSubmodModJson(
							outputDirectory,
							packPath,
							category,
							manifest.output.mod
						);

					const int64_t packDurationUs =
						std::chrono::duration_cast<std::chrono::microseconds>(
							std::chrono::steady_clock::now() - packStarted
						).count();
					GenerationEvent event{
						GenerationEventKind::PACK_GENERATED,
						"Pack",
						category.id,
						{},
						1,
						1,
						0,
						std::nullopt,
						pathToUtf8(packPath),
						packDurationUs / 1000,
						sourceBytes,
						fileBytes(packPath),
					};
					event.category = category.id;
					event.resourcePath = category.pack->path;
					event.sourceArchive =
						pathToUtf8(stageDirectory);
					event.resourceType = "zip";
					event.commitUs = packDurationUs;
					events.report(event);
				}
			}
		}
		if(!cancellation.isCancelled())
		{
			if(packSafeToCleanStage)
				std::filesystem::remove_all(stageDirectory, removeError);
			reportCompletedUnit(category.id, 0, "Pack");
		}
		outputContext->second.archiveEntries.clear();
	};

	const auto runCategory = [&](const DiscoveredCategory & discoveredCategory)
	{
		const ManifestCategory & category = *discoveredCategory.category;
		const auto outputContext = categoryOutputs.find(category.id);
		if(outputContext == categoryOutputs.end())
			throw std::logic_error(
				"Category output context is missing for '" + category.id + "'."
			);
		const std::filesystem::path & stageDirectory =
			outputContext->second.stageDirectory;
		const std::filesystem::path & contentRoot =
			outputContext->second.contentRoot;
		const PipelinePlan categoryPlan = makePipelinePlan(
			manifest,
			category.algorithm
		);
		const size_t categoryFailureBaseline = failed;
		std::vector<PendingAnimationLayout> pendingAnimationLayouts;

		for(const ResolvedAsset & asset : discoveredCategory.assets)
		{
			if(cancellation.isCancelled())
				break;
			if(!manifest.execution.cancelFile.empty()
				&& std::filesystem::is_regular_file(
					resolveManifestPath(manifest, manifest.execution.cancelFile)
				))
			{
				cancellation.cancel();
				break;
			}

			const std::vector<int> & scales = outputScales(manifest, *asset.definition);
			if(asset.type == ManifestInputType::IMAGE)
			{
				bool hasUnhandledScale = false;
				for(const int scale : scales)
				{
					const std::filesystem::path output =
						contentRoot
						/ categoryImageRelativeOutput(
							asset,
							scale,
							scales.size()
						);
					registerOutput(category.id, output);
					if(!handledMappedOutputs.contains(normalizedOutputPath(output)))
						hasUnhandledScale = true;
				}
				if(!hasUnhandledScale)
					continue;

				DecodedImage sourceInfo;
				std::string error;
				if(!decodeAssetImage(asset, sourceInfo, error))
				{
					++failed;
					events.report(GenerationEvent{
						GenerationEventKind::ERROR_MESSAGE,
						"Decode",
						asset.runtimeId,
						error,
					});
					for(const int scale : scales)
					{
						const std::filesystem::path output =
							contentRoot
							/ categoryImageRelativeOutput(
								asset,
								scale,
								scales.size()
							);
						if(!handledMappedOutputs.contains(normalizedOutputPath(output)))
							reportCompletedUnit(asset.runtimeId, scale);
					}
					if(!manifest.execution.continueOnError)
						break;
					continue;
				}
				auto sourceImage = std::make_shared<DecodedImage>(sourceInfo);
				const bool terrainTile =
					category.algorithm == CategoryAlgorithm::TERRAIN_SEAM_HD;
				for(const int scale : scales)
				{
					if(cancellation.isCancelled())
						break;
					const std::filesystem::path relativeOutput =
						categoryImageRelativeOutput(
							asset,
							scale,
							scales.size()
						);

					const std::filesystem::path output = contentRoot / relativeOutput;
					registerOutput(category.id, output);
					if(handledMappedOutputs.contains(normalizedOutputPath(output)))
						continue;
					const std::optional<ManifestRefine> assetRefine =
						(asset.definition != nullptr
							&& asset.definition->refine.has_value()
							&& !asset.definition->refine->prompt.empty())
							? asset.definition->refine
							: std::nullopt;
					if(assetRefine.has_value()
						&& !overrides.force
						&& !manifest.output.overwrite
						&& manifest.output.resume
						&& hasRefineMarker(
							output,
							stageDirectory,
							outputContext->second.archiveEntries
						)
						&& outputFileOrArchiveMatchesDimensions(
							output,
							stageDirectory,
							outputContext->second.archiveEntries,
							sourceInfo.width * static_cast<uint32_t>(scale),
							sourceInfo.height * static_cast<uint32_t>(scale)
						))
					{
						pendingRefineTasks.push_back(PendingRefineTask{
							category.id,
							output,
							category.pack ? outputContext->second.packPath : std::filesystem::path{},
							category.pack ? makeArchiveEntryKey(output, stageDirectory) : std::string{},
							*assetRefine,
							asset.runtimeId + " x" + std::to_string(scale),
							pathToUtf8(relativeOutput),
							scale,
						});
						++skipped;
						GenerationEvent event{
							GenerationEventKind::SKIPPED,
							"Resume",
							asset.runtimeId,
							"pendingRefine",
							0,
							0,
							scale,
							std::nullopt,
							pathToUtf8(output),
							0,
							assetBytes(asset),
							fileBytes(output),
						};
						event.sourcePath = pathToUtf8(asset.source);
						event.resourcePath = pathToUtf8(relativeOutput);
						event.category = asset.category->id;
						event.sourceArchive = asset.definition->source.originPath;
						event.sourceEntry = asset.definition->source.originEntry;
						event.resourceType = "image";
						events.report(event);
						reportCompletedUnit(asset.runtimeId, scale);
						continue;
					}
					if(!overrides.force
						&& !manifest.output.overwrite
						&& manifest.output.resume
						&& outputComplete(
							output,
							stageDirectory,
							outputContext->second.archiveEntries,
							scale,
							sourceInfo.width,
							sourceInfo.height
						))
					{
						++skipped;
						GenerationEvent event{
							GenerationEventKind::SKIPPED,
							"Resume",
							asset.runtimeId,
							"outputComplete",
							0,
							0,
							scale,
							std::nullopt,
							pathToUtf8(output),
							0,
							assetBytes(asset),
							fileBytes(output),
						};
						const CachedSourceHash & sourceHash = sourceHashFor(asset);
						event.contentHash = sourceHash.hash;
						event.sourceReadUs = sourceHash.timings.sourceReadUs;
						event.decodeUs = sourceHash.timings.decodeUs;
						event.sourcePath = pathToUtf8(asset.source);
						event.resourcePath = pathToUtf8(relativeOutput);
						event.category = asset.category->id;
						event.sourceArchive = asset.definition->source.originPath;
						event.sourceEntry = asset.definition->source.originEntry;
						event.resourceType = "image";
						events.report(event);
						reportCompletedUnit(asset.runtimeId, scale);
						continue;
					}
					const std::string assetId =
						asset.runtimeId + " x" + std::to_string(scale);
					const std::string resourcePath =
						pathToUtf8(relativeOutput);
					const std::string categoryId = asset.category->id;
					const std::string originPath =
						asset.definition->source.originPath;
					const std::string originEntry =
						asset.definition->source.originEntry;
					assetTasks.enqueue(
						assetId,
						[
							&runAsset,
							&events,
							&failed,
							&counterMutex,
							sourceImage,
							output,
							scale,
							bits = isTownBuildingResource(resourcePath)
								? 8
								: quantizationBits(
									manifest,
									sourceInfo.quantizationBits,
									categoryPlan.upscale == "upscale.seedvr2",
									asset.definition->quantization
								),
							assetId,
							resourcePath,
							categoryId,
							originPath,
							originEntry,
							plan = categoryPlan,
							terrainTile,
							seedVr2Seed = asset.definition->seed,
							assetRefine,
							assetEdgeFeather = asset.definition->edgeFeather,
							assetDenoise = asset.definition->denoise
						]()
						{
							if(assetRefine.has_value())
							{
								std::string markerError;
								if(!writeRefineMarker(output, *assetRefine, markerError))
								{
									events.report(GenerationEvent{
										GenerationEventKind::ERROR_MESSAGE,
										"Refine",
										assetId,
										markerError,
										0,
										0,
										scale,
									});
									std::lock_guard lock(counterMutex);
									++failed;
									return false;
								}
							}
							const bool generatedOk = runAsset(
								{},
								sourceImage,
								output,
								scale,
								bits,
								assetId,
								resourcePath,
								categoryId,
								originPath,
								originEntry,
								"image",
								plan,
								terrainTile,
								nullptr,
								0,
								seedVr2Seed,
								assetEdgeFeather,
								assetDenoise
							);
							if(!generatedOk
								&& assetRefine.has_value()
								&& !std::filesystem::is_regular_file(output))
							{
								removeRefineMarker(output);
							}
							return generatedOk;
						},
						[
							&reportCompletedUnit,
							&categoryDirty,
							&cancellation,
							&manifest,
							&pendingRefineTasks,
							assetId = asset.runtimeId,
							fullAssetId = assetId,
							resourcePath,
							output,
							packPath = category.pack
								? outputContext->second.packPath
								: std::filesystem::path{},
							archiveEntryKey = category.pack
								? makeArchiveEntryKey(output, stageDirectory)
								: std::string{},
							categoryId,
							scale,
							assetRefine
						](bool generatedOutput)
						{
							reportCompletedUnit(assetId, scale);
							if(generatedOutput)
							{
								categoryDirty[categoryId] = true;
								if(assetRefine.has_value())
								{
									pendingRefineTasks.push_back(PendingRefineTask{
										categoryId,
										output,
										packPath,
										archiveEntryKey,
										*assetRefine,
										fullAssetId,
										resourcePath,
										scale,
									});
								}
							}
							else if(!manifest.execution.continueOnError)
								cancellation.cancel();
						}
					);
				}
			}
			else
			{
				DefAnimation animation;
				std::string error;
				if(!decodeAssetAnimation(asset, animation, error))
				{
					if(error == "DEF contains no decodable frames.")
					{
						++skipped;
						events.report(GenerationEvent{
							GenerationEventKind::WARNING,
							"Decode",
							asset.runtimeId,
							error,
						});
						for(const int scale : scales)
							reportCompletedUnit(asset.runtimeId, scale);
						continue;
					}
					++failed;
					events.report(GenerationEvent{
						GenerationEventKind::ERROR_MESSAGE,
						"Decode",
						asset.runtimeId,
						error,
					});
					for(const int scale : scales)
						reportCompletedUnit(asset.runtimeId, scale);
					if(!manifest.execution.continueOnError)
						break;
					continue;
				}

				const bool terrainTile =
					category.algorithm == CategoryAlgorithm::TERRAIN_SEAM_HD;
				const bool batchSeedVr2Animation =
					asset.animationBatch
					&& asset.type == ManifestInputType::ANIMATION
					&& categoryPlan.upscale == "upscale.seedvr2"
					&& currentConfig->seedVr2Backend != nullptr;
				TerrainTileFamily terrainFamily;
				std::shared_ptr<const TerrainTileFamily> terrainFamilyPtr;
				if(terrainTile
					&& animation.groups.size() == 1
					&& animation.groups.begin()->first == 0)
				{
					std::vector<TerrainFrameView> views;
					const auto & frames = animation.groups.begin()->second;
					views.reserve(frames.size());
					for(const DefFrame & frame : frames)
					{
						views.push_back(TerrainFrameView{
							frame.width,
							frame.height,
							&frame.pixels,
						});
					}
					terrainFamily = analyzeTerrainTileFamily(views);
					if(terrainFamily.valid)
					{
						terrainFamilyPtr =
							std::make_shared<const TerrainTileFamily>(
								terrainFamily
							);
					}
				}
				for(const int scale : scales)
				{
					if(cancellation.isCancelled())
						break;
					const std::filesystem::path base =
						categoryAnimationBase(asset, scale);

					const std::filesystem::path scaleRoot =
						contentRoot / animationScaleRoot(scale);
					const std::filesystem::path frameRoot = scaleRoot / base;
					const std::filesystem::path layoutPath =
						scaleRoot / (base.generic_wstring() + L".JSON");
					registerOutput(category.id, layoutPath);

					std::map<size_t, std::vector<std::filesystem::path>> frameFiles;
					auto animationFailed =
						std::make_shared<std::atomic_bool>(false);
					auto animationChanged =
						std::make_shared<std::atomic_bool>(false);
					const auto resolveFrameSeed = [&](
						size_t flatIdx
					) -> std::optional<int>
					{
						if(asset.definition != nullptr)
						{
							const int frameNumber = static_cast<int>(flatIdx) + 1;
							const auto & frameSeeds = asset.definition->frameSeeds;
							const auto it = frameSeeds.find(frameNumber);
							if(it != frameSeeds.end() && it->second >= 0)
								return it->second;
							if(asset.definition->seed.has_value())
								return asset.definition->seed;
						}
						return std::nullopt;
					};
					const auto resolveFrameRefine = [&](
						size_t flatIdx
					) -> std::optional<ManifestRefine>
					{
						if(asset.definition != nullptr)
						{
							const int frameNumber = static_cast<int>(flatIdx) + 1;
							const auto & frameRefines = asset.definition->frameRefines;
							const auto it = frameRefines.find(frameNumber);
							if(it != frameRefines.end() && !it->second.prompt.empty())
								return it->second;
						}
						return std::nullopt;
					};
					const auto resolveFrameEdgeFeather = [&](
						size_t flatIdx
					) -> std::optional<ManifestEdgeFeather>
					{
						if(asset.definition != nullptr)
						{
							const int frameNumber = static_cast<int>(flatIdx) + 1;
							const auto & frameFeathers = asset.definition->frameEdgeFeathers;
							const auto it = frameFeathers.find(frameNumber);
							if(it != frameFeathers.end() && !it->second.empty())
								return it->second;
							if(asset.definition->edgeFeather.has_value()
								&& !asset.definition->edgeFeather->empty())
							{
								return asset.definition->edgeFeather;
							}
						}
						return std::nullopt;
					};
					size_t groupFlatOffset = 0;
					for(const auto & [groupIndex, frames] : animation.groups)
					{
						const size_t currentGroupOffset = groupFlatOffset;
						groupFlatOffset += frames.size();
						if(cancellation.isCancelled())
							break;
						struct PlannedAnimationFrame
						{
							size_t frameIndex = 0;
							std::shared_ptr<DecodedImage> image;
							std::filesystem::path output;
							std::string progressId;
							std::string contentHash;
							bool generate = false;
							bool resumePendingRefine = false;
							bool handledByMapping = false;
							std::optional<ManifestRefine> refine;
						};
						std::vector<PlannedAnimationFrame> planned;
						planned.reserve(frames.size());
						for(size_t frameIndex = 0; frameIndex < frames.size(); ++frameIndex)
						{
							const std::filesystem::path frameOutput =
								categoryAnimationFrameOutput(
									asset,
									contentRoot,
									frameRoot,
									groupIndex,
									frameIndex,
									scale
								);
							registerOutput(category.id, frameOutput);
							const std::string frameOutputKey =
								normalizedOutputPath(frameOutput);
							if(handledMappedOutputs.contains(frameOutputKey))
							{
								if(changedMappedOutputs.contains(frameOutputKey))
								{
									animationChanged->store(
										true,
										std::memory_order_release
									);
								}
								if(failedMappedOutputs.contains(frameOutputKey))
								{
									animationFailed->store(
										true,
										std::memory_order_release
									);
								}
								planned.push_back(PlannedAnimationFrame{
									frameIndex,
									nullptr,
									frameOutput,
									{},
									{},
									false,
									false,
									true,
									std::nullopt,
								});
								continue;
							}

							const DefFrame & frame = frames[frameIndex];
							auto frameImage = std::make_shared<DecodedImage>();
							frameImage->width = frame.width;
							frameImage->height = frame.height;
							const bool townBuilding =
								isTownBuildingResource(
									pathToUtf8(asset.resourcePath)
								);
							frameImage->quantizationBits = townBuilding
								? 8
								: quantizationBits(
									manifest,
									5,
									categoryPlan.upscale == "upscale.seedvr2",
									asset.definition->quantization
								);
							frameImage->pixels = frame.pixels;
							if(terrainFamily.valid && groupIndex == 0)
							{
								normalizeTerrainTileFrame(
									terrainFamily,
									static_cast<uint32_t>(frameIndex),
									*frameImage
								);
							}

							const std::string frameProgressId =
								asset.runtimeId
								+ " group " + std::to_string(groupIndex)
								+ " frame " + std::to_string(frameIndex)
								+ " x" + std::to_string(scale);

							const std::optional<ManifestRefine> frameRefine =
								resolveFrameRefine(currentGroupOffset + frameIndex);
							const bool resumePendingRefine = frameRefine.has_value()
								&& !overrides.force
								&& !manifest.output.overwrite
								&& manifest.output.resume
								&& hasRefineMarker(
									frameOutput,
									stageDirectory,
									outputContext->second.archiveEntries
								)
								&& outputFileOrArchiveMatchesDimensions(
									frameOutput,
									stageDirectory,
									outputContext->second.archiveEntries,
									frameImage->width * static_cast<uint32_t>(scale),
									frameImage->height * static_cast<uint32_t>(scale)
								);
							const bool generate = !resumePendingRefine
								&& (overrides.force
									|| manifest.output.overwrite
									|| !manifest.output.resume
									|| !outputComplete(
										frameOutput,
										stageDirectory,
										outputContext->second.archiveEntries,
										scale,
										frameImage->width,
										frameImage->height
									));
							planned.push_back(PlannedAnimationFrame{
								frameIndex,
								frameImage,
								frameOutput,
								frameProgressId,
								{},
								generate,
								resumePendingRefine,
								false,
								frameRefine,
							});
						}

						bool batchFailed = false;
						const size_t pendingCount = static_cast<size_t>(
							std::count_if(
								planned.begin(),
								planned.end(),
								[](const PlannedAnimationFrame & frame)
								{
									return frame.generate;
								}
							)
						);
						if(batchSeedVr2Animation
							&& planned.size() > 1
							&& pendingCount > 0)
						{
							const bool allHaveImages = std::all_of(
								planned.begin(),
								planned.end(),
								[](const PlannedAnimationFrame & frame)
								{
									return !frame.handledByMapping
										&& frame.image != nullptr;
								}
							);
							const int defaultSeed =
								currentConfig->seedVr2Backend->defaultSeed();
							int groupEffectiveSeed = defaultSeed;
							std::optional<int> groupSeedOverride;
							bool uniformSeed = allHaveImages;
							if(uniformSeed)
							{
								for(size_t i = 0; i < planned.size(); ++i)
								{
									const std::optional<int> frameSeed =
										resolveFrameSeed(currentGroupOffset + i);
									const int effective =
										frameSeed.value_or(defaultSeed);
									if(i == 0)
									{
										groupEffectiveSeed = effective;
										groupSeedOverride = frameSeed;
									}
									else if(effective != groupEffectiveSeed)
									{
										uniformSeed = false;
										break;
									}
								}
							}

							if(uniformSeed)
							{
								bool needsInference = false;
								for(PlannedAnimationFrame & frame : planned)
								{
									frame.contentHash = hashImage(*frame.image);
									if(!frame.generate)
										continue;
									bool cached = false;
									if(currentConfig->cache)
									{
										const std::string key = seedVr2CacheKey(
											currentConfig->model,
											4,
											groupEffectiveSeed,
											frame.contentHash
										);
										const auto cachedImage =
											currentConfig->cache->get(key);
										cached = cachedImage
											&& cachedImage->width
												== frame.image->width * 4
											&& cachedImage->height
												== frame.image->height * 4;
									}
									if(!cached)
										needsInference = true;
								}

								if(needsInference)
								{
									if(cancellation.isCancelled())
									{
										batchFailed = true;
										animationFailed->store(
											true,
											std::memory_order_release
										);
									}
									else
									{
										// Deduplicate identical frames within the group in first-appearance order.
										std::vector<const DecodedImage *> batchSources;
										std::vector<size_t> uniqueBatchSlot(planned.size(), 0);
										std::vector<size_t> uniqueGenerateConsumers;
										std::unordered_map<std::string, size_t> seenUniqueFrames;
										batchSources.reserve(planned.size());
										uniqueGenerateConsumers.reserve(planned.size());
										seenUniqueFrames.reserve(planned.size());
										for(size_t frameIndex = 0;
											frameIndex < planned.size();
											++frameIndex)
										{
											const PlannedAnimationFrame & frame =
												planned[frameIndex];
											const std::string dedupKey =
												frame.contentHash
												+ "#" + std::to_string(frame.image->width)
												+ "x" + std::to_string(frame.image->height);
											const auto [it, inserted] =
												seenUniqueFrames.emplace(
													dedupKey,
													batchSources.size()
												);
											if(inserted)
											{
												batchSources.push_back(frame.image.get());
												uniqueGenerateConsumers.push_back(0);
											}
											uniqueBatchSlot[frameIndex] = it->second;
											if(frame.generate)
												++uniqueGenerateConsumers[it->second];
										}
										if(batchSources.size() > 1)
										{
										std::vector<DecodedImage> batchOutputs;
										std::string batchError;
										SeedVr2BackendStatus status =
											currentConfig->seedVr2Backend->upscaleAnimation(
												batchSources,
												batchOutputs,
												4,
												batchError,
												cancellation,
												groupSeedOverride
											);
										if(status == SeedVr2BackendStatus::COMPLETED
											&& batchOutputs.size() != batchSources.size())
										{
											status = SeedVr2BackendStatus::FAILED;
											batchError =
												"SeedVR2 returned an unexpected number of animation frames.";
										}
										if(status == SeedVr2BackendStatus::COMPLETED)
										{
											for(size_t slot = 0;
												slot < batchSources.size();
												++slot)
											{
												if(batchOutputs[slot].width
														!= batchSources[slot]->width * 4
													|| batchOutputs[slot].height
														!= batchSources[slot]->height * 4)
												{
													batchError =
														"SeedVR2 returned an unexpected animation frame extent.";
													status = SeedVr2BackendStatus::FAILED;
													break;
												}
											}
										}
										if(status == SeedVr2BackendStatus::COMPLETED)
										{
											std::vector<bool> cachedUnique(
												batchSources.size(),
												false
											);
											for(size_t frameIndex = 0;
												frameIndex < planned.size();
												++frameIndex)
											{
												PlannedAnimationFrame & frame =
													planned[frameIndex];
												const size_t slot =
													uniqueBatchSlot[frameIndex];
												const std::string key = seedVr2CacheKey(
													currentConfig->model,
													4,
													groupEffectiveSeed,
													frame.contentHash
												);
												if(currentConfig->cache && !cachedUnique[slot])
												{
													currentConfig->cache->put(
														key,
														batchOutputs[slot]
													);
													cachedUnique[slot] = true;
												}
												if(frame.generate
													&& currentConfig->seedVr2Precomputed)
												{
													const size_t remaining =
														--uniqueGenerateConsumers[slot];
													if(remaining == 0)
													{
														currentConfig->seedVr2Precomputed->put(
															key + "#" + frame.progressId,
															std::move(batchOutputs[slot])
														);
													}
													else
													{
														currentConfig->seedVr2Precomputed->put(
															key + "#" + frame.progressId,
															batchOutputs[slot]
														);
													}
												}
											}
										}
										if(status != SeedVr2BackendStatus::COMPLETED)
										{
											batchFailed = true;
											animationFailed->store(
												true,
												std::memory_order_release
											);
											if(status == SeedVr2BackendStatus::CANCELLED)
											{
												cancellation.cancel();
											}
											else
											{
												{
													std::lock_guard lock(counterMutex);
													failed += pendingCount;
												}
												events.report(GenerationEvent{
													GenerationEventKind::ERROR_MESSAGE,
													"Upscale",
													asset.runtimeId
														+ " group "
														+ std::to_string(groupIndex),
													batchError,
													0,
													0,
													scale,
												});
												for(const PlannedAnimationFrame & frame : planned)
												{
													if(frame.generate)
													{
														reportCompletedUnit(
															frame.progressId,
															scale
														);
													}
												}
												if(!manifest.execution.continueOnError)
													cancellation.cancel();
											}
										}
										}
									}
								}
							}
						}

						for(const PlannedAnimationFrame & plannedFrame : planned)
						{
							const size_t frameIndex = plannedFrame.frameIndex;
							const std::filesystem::path & frameOutput =
								plannedFrame.output;
							if(plannedFrame.handledByMapping)
							{
								frameFiles[groupIndex].push_back(frameOutput);
								continue;
							}
							const std::shared_ptr<DecodedImage> & frameImage =
								plannedFrame.image;
							const std::string & frameProgressId =
								plannedFrame.progressId;
							if(plannedFrame.resumePendingRefine)
							{
								const std::string resourcePath =
									asset.definition->output.empty()
										? pathToUtf8(asset.resourcePath)
										: asset.definition->output;
								pendingRefineTasks.push_back(PendingRefineTask{
									asset.category->id,
									frameOutput,
									category.pack ? outputContext->second.packPath : std::filesystem::path{},
									category.pack ? makeArchiveEntryKey(frameOutput, stageDirectory) : std::string{},
									*plannedFrame.refine,
									frameProgressId,
									resourcePath,
									scale,
								});
								++skipped;
								GenerationEvent event{
									GenerationEventKind::SKIPPED,
									"Resume",
									asset.runtimeId,
									"pendingRefine",
									0,
									0,
									scale,
									std::nullopt,
									pathToUtf8(frameOutput),
									0,
									static_cast<int64_t>(frameImage->pixels.size()),
									fileBytes(frameOutput),
								};
								event.sourcePath = pathToUtf8(asset.source);
								event.resourcePath = resourcePath;
								event.category = asset.category->id;
								event.sourceArchive = asset.definition->source.originPath;
								event.sourceEntry = asset.definition->source.originEntry;
								event.resourceType = "animation_frame";
								events.report(event);
								reportCompletedUnit(frameProgressId, scale);
								frameFiles[groupIndex].push_back(frameOutput);
								continue;
							}
							if(plannedFrame.generate)
							{
								if(batchFailed)
								{
									frameFiles[groupIndex].push_back(frameOutput);
									continue;
								}
								const std::string assetId = frameProgressId;
								const std::string resourcePath =
									asset.definition->output.empty()
										? pathToUtf8(asset.resourcePath)
										: asset.definition->output;
								const std::string categoryId =
									asset.category->id;
								const std::string originPath =
									asset.definition->source.originPath;
								const std::string originEntry =
									asset.definition->source.originEntry;
								const bool townBuilding =
									isTownBuildingResource(
										pathToUtf8(asset.resourcePath)
									);
								const std::optional<ManifestRefine> frameRefine =
									plannedFrame.refine;
								assetTasks.enqueue(
									assetId,
									[
										&runAsset,
										&events,
										&failed,
										&counterMutex,
										frameImage,
										frameOutput,
										scale,
										bits = townBuilding
											? 8
											: quantizationBits(
												manifest,
												5,
												categoryPlan.upscale == "upscale.seedvr2",
												asset.definition->quantization
											),
										assetId,
										resourcePath,
										categoryId,
										originPath,
										originEntry,
										plan = categoryPlan,
										terrainTile,
										terrainFamilyPtr,
										terrainFrameIndex =
											static_cast<uint32_t>(frameIndex),
										seedVr2Seed = resolveFrameSeed(
											currentGroupOffset + frameIndex
										),
										frameRefine,
										frameEdgeFeather = resolveFrameEdgeFeather(
											currentGroupOffset + frameIndex
										),
										assetDenoise = asset.definition->denoise
									]()
									{
										if(frameRefine.has_value())
										{
											std::string markerError;
											if(!writeRefineMarker(frameOutput, *frameRefine, markerError))
											{
												events.report(GenerationEvent{
													GenerationEventKind::ERROR_MESSAGE,
													"Refine",
													assetId,
													markerError,
													0,
													0,
													scale,
												});
												std::lock_guard lock(counterMutex);
												++failed;
												return false;
											}
										}
										const bool generatedOk = runAsset(
											{},
											frameImage,
											frameOutput,
											scale,
											bits,
											assetId,
											resourcePath,
											categoryId,
											originPath,
											originEntry,
											"animation_frame",
											plan,
											terrainTile,
											terrainFamilyPtr,
											terrainFrameIndex,
											seedVr2Seed,
											frameEdgeFeather,
											assetDenoise
										);
										if(!generatedOk
											&& frameRefine.has_value()
											&& !std::filesystem::is_regular_file(frameOutput))
										{
											removeRefineMarker(frameOutput);
										}
										return generatedOk;
									},
									[
										animationChanged,
										animationFailed,
										&cancellation,
										&manifest,
										&reportCompletedUnit,
										&pendingRefineTasks,
										frameProgressId,
										resourcePath,
										frameOutput,
										packPath = category.pack
											? outputContext->second.packPath
											: std::filesystem::path{},
										archiveEntryKey = category.pack
											? makeArchiveEntryKey(frameOutput, stageDirectory)
											: std::string{},
										categoryId,
										scale,
										frameRefine
									](bool generatedFrame)
									{
										reportCompletedUnit(
											frameProgressId,
											scale
										);
										if(generatedFrame)
										{
											animationChanged->store(
												true,
												std::memory_order_release
											);
											if(frameRefine.has_value())
											{
												pendingRefineTasks.push_back(PendingRefineTask{
													categoryId,
													frameOutput,
													packPath,
													archiveEntryKey,
													*frameRefine,
													frameProgressId,
													resourcePath,
													scale,
												});
											}
										}
										else
										{
											animationFailed->store(
												true,
												std::memory_order_release
											);
											if(!manifest.execution.continueOnError)
												cancellation.cancel();
										}
									}
								);
							}
							else
							{
								++skipped;
								GenerationEvent event{
									GenerationEventKind::SKIPPED,
									"Resume",
									asset.runtimeId,
									"outputComplete",
									0,
									0,
									scale,
									std::nullopt,
									pathToUtf8(frameOutput),
									0,
									static_cast<int64_t>(frameImage->pixels.size()),
									fileBytes(frameOutput),
								};
								event.contentHash = hashImage(*frameImage);
								event.sourcePath = pathToUtf8(asset.source);
								event.resourcePath = asset.definition->output.empty()
									? pathToUtf8(asset.resourcePath)
									: asset.definition->output;
								event.category = asset.category->id;
								event.sourceArchive =
									asset.definition->source.originPath;
								event.sourceEntry =
									asset.definition->source.originEntry;
								event.resourceType = "animation_frame";
								events.report(event);
								reportCompletedUnit(frameProgressId, scale);
							}
							frameFiles[groupIndex].push_back(frameOutput);
						}
						if(cancellation.isCancelled())
							break;
						if(animationFailed->load(std::memory_order_acquire)
							&& !manifest.execution.continueOnError)
							break;
					}
					if(!cancellation.isCancelled()
						&& manifest.generation.animations.writeLayouts)
					{
						pendingAnimationLayouts.push_back(
							PendingAnimationLayout{
								layoutPath,
								base.parent_path(),
								asset.resourcePath,
								std::move(frameFiles),
								animationChanged,
								animationFailed,
								&outputContext->second,
							}
						);
					}
					if(animationFailed->load(std::memory_order_acquire)
						&& !manifest.execution.continueOnError)
						break;
				}
			}
		}

		assetTasks.drain();
		for(PendingAnimationLayout & pending : pendingAnimationLayouts)
		{
			if(pending.failed->load(std::memory_order_acquire))
			{
				continue;
			}
			const std::string layout = animationLayoutContent(
				pending.layoutPath,
				pending.basePath,
				HighResMvp::pathFromUtf8(
					pathToUtf8(pending.resourcePath)
				),
				pending.frameFiles
			);
			bool changed = pending.changed->load(
				std::memory_order_acquire
			);
			if(overrides.force
				|| manifest.output.overwrite
				|| !manifest.output.resume
				|| changed
				|| !packagedFileMatches(
					pending.layoutPath,
					layout,
					pending.outputContext->stageDirectory,
					pending.outputContext->archiveEntries
				))
			{
				writeTextFile(pending.layoutPath, layout);
				changed = true;
			}
			if(changed)
				categoryDirty[category.id] = true;
		}
		pendingAnimationLayouts.clear();
		if(failed > categoryFailureBaseline)
			failedCategories.insert(category.id);

		if(category.pack && !cancellation.isCancelled())
		{
			packCategory(category);
		}
		else
		{
			outputContext->second.archiveEntries.clear();
		}
		for(const ResolvedAsset & asset : discoveredCategory.assets)
			asset.sourceBytes.reset();
		archiveCache->entries.clear();
		archiveCache->archive.clear();
		archiveCache->cachedFileCount.store(0, std::memory_order_relaxed);
		archiveCache->cachedBytes.store(0, std::memory_order_relaxed);
		reportCacheMetrics(false);
	};

	for(const DiscoveredCategory & discoveredCategory : discoveredCategories)
	{
		if(cancellation.isCancelled())
			break;
		if(mappingTargetCategories.contains(discoveredCategory.category->id))
			continue;
		runCategory(discoveredCategory);
	}
	if(!cancellation.isCancelled())
		runMappings();
	for(const DiscoveredCategory & discoveredCategory : discoveredCategories)
	{
		if(cancellation.isCancelled())
			break;
		if(!mappingTargetCategories.contains(discoveredCategory.category->id))
			continue;
		runCategory(discoveredCategory);
	}

	// Run semantic post-processing only after all super-resolution tasks finish
	// and SeedVR2/Real-ESRGAN VRAM has been released.
	if(!pendingRefineTasks.empty() && !cancellation.isCancelled())
	{
		currentConfig->seedVr2Backend.reset();
		currentConfig->realEsrganBackend.reset();
#if defined(HIGHRES_REALESRGAN_HAS_GFPGAN)
		currentConfig->faceRestorer.reset();
#endif
		if(currentConfig->seedVr2Precomputed)
			currentConfig->seedVr2Precomputed->clear();

		events.report(GenerationEvent{
			GenerationEventKind::LOG,
			"Refine",
			{},
			"Released super-resolution backends; starting AI post-processing for "
				+ std::to_string(pendingRefineTasks.size()) + " image(s).",
		});

		ImageRefineBackendConfiguration refineConfig;
		if(!manifest.generation.imageRefine.configPath.empty())
		{
			refineConfig.configPath = resolveManifestPath(
				manifest,
				manifest.generation.imageRefine.configPath
			);
		}
		if(!manifest.generation.imageRefine.pythonExecutable.empty())
		{
			refineConfig.pythonExecutable = resolveManifestPath(
				manifest,
				manifest.generation.imageRefine.pythonExecutable
			);
		}
		if(!manifest.generation.imageRefine.comfyDir.empty())
		{
			refineConfig.comfyDirectory = resolveManifestPath(
				manifest,
				manifest.generation.imageRefine.comfyDir
			);
		}
		if(!manifest.generation.imageRefine.modelsDir.empty())
		{
			refineConfig.modelsDirectory = resolveManifestPath(
				manifest,
				manifest.generation.imageRefine.modelsDir
			);
		}
		else if(!currentConfig->modelDirectory.empty()
			&& std::filesystem::is_directory(currentConfig->modelDirectory / L"flux2-runtime"))
		{
			refineConfig.modelsDirectory = currentConfig->modelDirectory / L"flux2";
		}
		refineConfig.gpu = currentConfig->gpu;
		std::set<std::string> requiredModels;
		for(const PendingRefineTask & task : pendingRefineTasks)
		{
			const std::string modelId = task.refine.model.empty()
				? manifest.generation.imageRefine.defaultModel
				: task.refine.model;
			requiredModels.insert(modelId.empty() ? std::string("flux2-klein-4b") : modelId);
			if(task.refine.matting.value_or(false))
				refineConfig.requireBiRefNet = true;
		}
		refineConfig.requiredModels.assign(requiredModels.begin(), requiredModels.end());

		std::string refineBackendError;
		std::shared_ptr<IImageRefineBackend> refineBackend =
			makeImageRefineBackend(refineConfig, refineBackendError);
		if(refineBackend == nullptr)
		{
			events.report(GenerationEvent{
				GenerationEventKind::ERROR_MESSAGE,
				"Refine",
				{},
				refineBackendError,
			});
			for(const PendingRefineTask & task : pendingRefineTasks)
			{
				++failed;
				failedCategories.insert(task.categoryId);
			}
		}
		else
		{
			events.report(GenerationEvent{
				GenerationEventKind::LOG,
				"Refine",
				{},
				"Image refine backend: " + refineBackend->name(),
			});
			size_t refineTempIndex = 0;
			for(const PendingRefineTask & task : pendingRefineTasks)
			{
				if(!manifest.execution.cancelFile.empty()
					&& std::filesystem::is_regular_file(
						resolveManifestPath(manifest, manifest.execution.cancelFile)
					))
				{
					cancellation.cancel();
				}
				if(cancellation.isCancelled())
					break;

				const auto refineStarted = std::chrono::steady_clock::now();
				const bool updateInPack = !std::filesystem::is_regular_file(task.outputPath)
					&& !task.packPath.empty()
					&& !task.archiveEntryKey.empty()
					&& std::filesystem::is_regular_file(task.packPath);

				HighResMvp::ZipArchiveEntries archiveEntries;
				HighResMvp::ZipArchiveTimestamps archiveTimestamps;
				std::string existingArchiveKey = task.archiveEntryKey;
				std::filesystem::path workingImagePath = task.outputPath;
				std::filesystem::path tempWorkingImage;
				const auto cleanupTempImage = [&]()
				{
					if(!tempWorkingImage.empty())
					{
						std::error_code ec;
						std::filesystem::remove(tempWorkingImage, ec);
					}
				};

				if(updateInPack)
				{
					std::string readError;
					if(!HighResMvp::readZipArchive(
						task.packPath,
						archiveEntries,
						readError,
						&archiveTimestamps
					))
					{
						++failed;
						failedCategories.insert(task.categoryId);
						events.report(GenerationEvent{
							GenerationEventKind::ERROR_MESSAGE,
							"Refine",
							task.assetId,
							"Failed to read pack '" + pathToUtf8(task.packPath)
								+ "' for post-processing: " + readError,
						});
						if(!manifest.execution.continueOnError)
						{
							cancellation.cancel();
							break;
						}
						continue;
					}
					const std::string targetLower = lowerAscii(task.archiveEntryKey);
					auto foundEntry = archiveEntries.end();
					for(auto it = archiveEntries.begin(); it != archiveEntries.end(); ++it)
					{
						if(lowerAscii(it->first) == targetLower)
						{
							foundEntry = it;
							break;
						}
					}
					if(foundEntry == archiveEntries.end())
					{
						++failed;
						failedCategories.insert(task.categoryId);
						events.report(GenerationEvent{
							GenerationEventKind::ERROR_MESSAGE,
							"Refine",
							task.assetId,
							"Missing archive entry '" + task.archiveEntryKey
								+ "' in pack '" + pathToUtf8(task.packPath) + "'.",
						});
						if(!manifest.execution.continueOnError)
						{
							cancellation.cancel();
							break;
						}
						continue;
					}
					existingArchiveKey = foundEntry->first;
					std::error_code dirError;
					std::filesystem::create_directories(workDirectory, dirError);
					tempWorkingImage = workDirectory
						/ (L"refine-entry-" + std::to_wstring(++refineTempIndex) + L".png");
					{
						std::ofstream out(tempWorkingImage, std::ios::binary | std::ios::trunc);
						out.write(
							reinterpret_cast<const char *>(foundEntry->second.data()),
							static_cast<std::streamsize>(foundEntry->second.size())
						);
						if(!out)
						{
							cleanupTempImage();
							++failed;
							failedCategories.insert(task.categoryId);
							events.report(GenerationEvent{
								GenerationEventKind::ERROR_MESSAGE,
								"Refine",
								task.assetId,
								"Failed to extract archive entry '" + existingArchiveKey
									+ "' for post-processing.",
							});
							if(!manifest.execution.continueOnError)
							{
								cancellation.cancel();
								break;
							}
							continue;
						}
					}
					workingImagePath = tempWorkingImage;
				}

				ImageRefineRequest request;
				request.inputPath = workingImagePath;
				request.outputPath = workingImagePath;
				request.prompt = task.refine.prompt;
				request.model = task.refine.model.empty()
					? manifest.generation.imageRefine.defaultModel
					: task.refine.model;
				request.seed = task.refine.seed.value_or(42);
				const int defaultSteps =
					(request.model == "qwen-image-2.1-turbo"
					 || request.model == "qwen-image-edit-2511")
					? 8
					: 4;
				request.steps = task.refine.steps.value_or(defaultSteps);
				request.cfg = task.refine.cfg.value_or(1.0);
				request.resolution = task.refine.resolution.value_or(640);
				request.scale = std::max(1, task.scale);
				request.tiled = task.refine.tiled.value_or(false);
				request.tileOverlap = task.refine.tileOverlap.value_or(256);
				request.contextPadding = task.refine.contextPadding.value_or(160);
				request.feather = task.refine.feather.value_or(16);
				request.matting = task.refine.matting.value_or(false);
				request.preserveColor = task.refine.preserveColor.value_or(false);
				if(!task.refine.referenceImage.empty())
				{
					request.referencePath = resolveManifestPath(
						manifest,
						task.refine.referenceImage
					);
				}
				request.contours.reserve(task.refine.contours.size());
				for(const ManifestRefineContour & contour : task.refine.contours)
				{
					ImageRefineContour targetContour;
					targetContour.include = contour.include;
					targetContour.points.reserve(contour.points.size());
					for(const ManifestRefineContourPoint & point : contour.points)
					{
						targetContour.points.push_back(ImageRefineContourPoint{
							point.x,
							point.y,
						});
					}
					request.contours.push_back(std::move(targetContour));
				}

				std::string refineError;
				const ImageRefineStatus status =
					refineBackend->refineImage(request, refineError, cancellation);
				if(status == ImageRefineStatus::COMPLETED)
				{
					bool committed = true;
					if(updateInPack)
					{
						std::ifstream refinedInput(workingImagePath, std::ios::binary);
						std::vector<unsigned char> refinedBytes{
							std::istreambuf_iterator<char>(refinedInput),
							std::istreambuf_iterator<char>(),
						};
						if((!refinedInput.eof() && !refinedInput.good()) || refinedBytes.empty())
						{
							committed = false;
							refineError = "Failed to read refined image back from "
								+ pathToUtf8(workingImagePath);
						}
						else
						{
							archiveEntries[existingArchiveKey] = std::move(refinedBytes);
							archiveTimestamps[existingArchiveKey] =
								zipDosTimestampFromFile(workingImagePath);
							const std::string markerLower =
								lowerAscii(existingArchiveKey + ".refine");
							for(auto it = archiveEntries.begin(); it != archiveEntries.end();)
							{
								if(lowerAscii(it->first) == markerLower)
								{
									archiveTimestamps.erase(it->first);
									it = archiveEntries.erase(it);
								}
								else
								{
									++it;
								}
							}
							const ZipDosTimestamp fallbackTimestamp =
								currentZipDosTimestamp();
							std::vector<ZipEntry> updatedZipEntries;
							updatedZipEntries.reserve(archiveEntries.size());
							for(auto & [entryPath, entryBytes] : archiveEntries)
							{
								const auto foundTimestamp =
									archiveTimestamps.find(entryPath);
								const ZipDosTimestamp timestamp =
									foundTimestamp != archiveTimestamps.end()
										? foundTimestamp->second
										: fallbackTimestamp;
								updatedZipEntries.push_back(ZipEntry{
									entryPath,
									std::move(entryBytes),
									timestamp.dosTime,
									timestamp.dosDate,
								});
							}
							std::string zipError;
							if(!writeDeterministicZip(
								task.packPath,
								std::move(updatedZipEntries),
								zipError,
								[&cancellation]()
								{
									return cancellation.isCancelled();
								}
							))
							{
								committed = false;
								refineError = "Failed to update pack '"
									+ pathToUtf8(task.packPath) + "': " + zipError;
							}
						}
					}
					cleanupTempImage();

					if(committed)
					{
						removeRefineMarker(task.outputPath);
						const int64_t elapsedMs =
							std::chrono::duration_cast<std::chrono::milliseconds>(
								std::chrono::steady_clock::now() - refineStarted
							).count();
						const std::string targetDesc = updateInPack
							? (existingArchiveKey + " in " + pathToUtf8(task.packPath))
							: pathToUtf8(task.outputPath);
						events.report(GenerationEvent{
							GenerationEventKind::LOG,
							"Refine",
							task.assetId,
							"Refined " + targetDesc
								+ " (seed=" + std::to_string(request.seed)
								+ ", " + std::to_string(elapsedMs) + " ms).",
						});
					}
					else if(!cancellation.isCancelled())
					{
						++failed;
						failedCategories.insert(task.categoryId);
						events.report(GenerationEvent{
							GenerationEventKind::ERROR_MESSAGE,
							"Refine",
							task.assetId,
							refineError,
						});
						if(!manifest.execution.continueOnError)
						{
							cancellation.cancel();
							break;
						}
					}
				}
				else if(status == ImageRefineStatus::CANCELLED)
				{
					cleanupTempImage();
					break;
				}
				else
				{
					cleanupTempImage();
					++failed;
					failedCategories.insert(task.categoryId);
					events.report(GenerationEvent{
						GenerationEventKind::ERROR_MESSAGE,
						"Refine",
						task.assetId,
						refineError,
					});
					if(!manifest.execution.continueOnError)
					{
						cancellation.cancel();
						break;
					}
				}
			}
			refineBackend.reset();
		}
	}

	if(cancellation.isCancelled())
	{
		events.report(GenerationEvent{
			GenerationEventKind::LOG,
			{},
			{},
			"Canceled.",
		});
		return GenerationRunSummary{
			.exitCode = 130,
			.cancelled = true,
			.generated = generated,
			.skipped = skipped,
			.failed = failed,
			.outputDirectory = outputDirectory,
			.modId = manifest.output.mod.id,
		};
	}

	writeModJson(
		outputDirectory,
		manifest.output.mod,
		manifest.categories,
		manifest.output.contentDirectory
	);
	writeMappings(outputDirectory / L"generation-mappings.json", manifest);
	std::filesystem::remove_all(workDirectory, removeError);
	return GenerationRunSummary{
		.exitCode = failed == 0 ? 0 : 1,
		.cancelled = false,
		.generated = generated,
		.skipped = skipped,
		.failed = failed,
		.outputDirectory = outputDirectory,
		.modId = manifest.output.mod.id,
	};
}

GenerationRunSummary LocalGenerationService::run(
	const GenerationJob & job,
	const GenerationRunOptions & options,
	GenerationEventSink & events,
	CancellationToken & cancellation
)
{
	try
	{
		return runGenerationJob(job, options, events, cancellation);
	}
	catch(const std::exception & exception)
	{
		events.report(GenerationEvent{
			GenerationEventKind::ERROR_MESSAGE,
			{},
			{},
			exception.what(),
		});
		return GenerationRunSummary{.exitCode = 1};
	}
	catch(...)
	{
		events.report(GenerationEvent{
			GenerationEventKind::ERROR_MESSAGE,
			{},
			{},
			"Unknown generation failure.",
		});
		return GenerationRunSummary{.exitCode = 1};
	}
}

int runManifest(
	const std::filesystem::path & manifestPath,
	const GenerationRunOptions & overrides
)
{
	ConsoleGenerationEventSink events;
	CancellationToken cancellation;
	try
	{
		ManifestCancellationScope cancellationHandler(cancellation);
		const GenerationJob manifest = loadManifest(manifestPath);
		LocalGenerationService service;
		const GenerationRunSummary result = service.run(
			manifest,
			overrides,
			events,
			cancellation
		);
		events.report(GenerationEvent{
			GenerationEventKind::LOG,
			{},
			{},
			"Generated: " + std::to_string(result.generated)
				+ ", skipped: " + std::to_string(result.skipped)
				+ ", failed: " + std::to_string(result.failed),
		});
		if(!result.outputDirectory.empty())
		{
			events.report(GenerationEvent{
				GenerationEventKind::LOG,
				{},
				{},
				"Output: " + wideToUtf8(result.outputDirectory.wstring()),
			});
		}
		return result.exitCode;
	}
	catch(const std::exception & exception)
	{
		events.report(GenerationEvent{
			GenerationEventKind::ERROR_MESSAGE,
			{},
			{},
			exception.what(),
		});
		return 1;
	}
	catch(...)
	{
		events.report(GenerationEvent{
			GenerationEventKind::ERROR_MESSAGE,
			{},
			{},
			"Unknown failure.",
		});
		return 1;
	}
}
}
