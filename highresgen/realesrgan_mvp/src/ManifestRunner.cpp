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
#include "LodArchive.h"
#include "Manifest.h"
#include "ManifestCodec.h"
#include "MappingProcessor.h"
#include "MvpStages.h"
#include "PathUtils.h"
#include "RealEsrganProcess.h"
#include "ZipWriter.h"

#include "highresgen/pipeline/PipelineRegistry.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <regex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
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

void writeBytes(
	const std::filesystem::path & path,
	const std::vector<unsigned char> & bytes
)
{
	std::filesystem::create_directories(path.parent_path());
	std::ofstream output(path, std::ios::binary | std::ios::trunc);
	if(!output)
		throw std::runtime_error("Failed to write " + path.string());
	if(!bytes.empty())
	{
		output.write(
			reinterpret_cast<const char *>(bytes.data()),
			static_cast<std::streamsize>(bytes.size())
		);
	}
	output.close();
	if(!output)
		throw std::runtime_error("Failed to write " + path.string());
}

bool outputComplete(
	const std::filesystem::path & output,
	int scale,
	const std::filesystem::path & input
)
{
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

void writeAnimationLayout(
	const std::filesystem::path & path,
	const std::filesystem::path & defFile,
	const std::map<size_t, std::vector<std::filesystem::path>> & frameFiles
)
{
	std::filesystem::create_directories(path.parent_path());
	std::ofstream output(path, std::ios::binary | std::ios::trunc);
	if(!output)
		throw std::runtime_error("Failed to write animation layout.");

	output << "{\n  \"sequences\": [";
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
				<< jsonEscape(relative.generic_string()) << "\""
				<< ", \"defFile\": \""
				<< jsonEscape(defFile.generic_string()) << "\""
				<< ", \"defGroup\": " << group
				<< ", \"defFrame\": " << frame
				<< '}';
		}
	}
	output << "\n  ]\n}\n";
}

void writeSparseAnimationLayout(
	const std::filesystem::path & path,
	const std::filesystem::path & defFile,
	const std::map<size_t, std::map<size_t, std::filesystem::path>> & frameFiles
)
{
	std::filesystem::create_directories(path.parent_path());
	std::ofstream output(path, std::ios::binary | std::ios::trunc);
	if(!output)
		throw std::runtime_error("Failed to write animation layout.");

	output << "{\n  \"sequences\": [";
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
				<< jsonEscape(relative.generic_string()) << "\""
				<< ", \"defFile\": \""
				<< jsonEscape(defFile.generic_string()) << "\""
				<< ", \"defGroup\": " << group
				<< ", \"defFrame\": " << frame
				<< '}';
		}
	}
	output << "\n  ]\n}\n";
}

void writeModJson(
	const std::filesystem::path & outputDirectory,
	const HighResMvp::ManifestMod & mod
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
		<< "  \"id\": \"" << jsonEscape(stringOr(mod.id, "vcmi.hd.realesrgan")) << "\",\n"
		<< "  \"name\": \"" << jsonEscape(stringOr(mod.name, "HD Graphics (Real-ESRGAN)")) << "\",\n"
		<< "  \"description\": \"" << jsonEscape(stringOr(mod.description, "Generated high-resolution graphics.")) << "\",\n"
		<< "  \"author\": \"" << jsonEscape(stringOr(mod.author, "VCMI")) << "\",\n"
		<< "  \"version\": \"" << jsonEscape(stringOr(mod.version, "1.0")) << "\",\n"
		<< "  \"contact\": \"" << jsonEscape(stringOr(mod.contact, "https://vcmi.eu")) << "\"\n"
		<< "}\n";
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

struct ResolvedAsset
{
	const HighResMvp::ManifestCategory * category = nullptr;
	const HighResMvp::ManifestInput * definition = nullptr;
	std::string runtimeId;
	std::filesystem::path source;
	std::filesystem::path resourcePath;
	HighResMvp::ManifestInputType type = HighResMvp::ManifestInputType::AUTO;
};

struct DiscoveredCategory
{
	const HighResMvp::ManifestCategory * category = nullptr;
	std::vector<ResolvedAsset> assets;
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
		return HighResMvp::decodeImage(asset.source, image, error);
	}

	HighResMvp::DefAnimation animation;
	if(!HighResMvp::decodeDefFile(asset.source, animation, error))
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
	bool recursive
)
{
	std::vector<std::filesystem::path> result;
	if(recursive)
	{
		for(const std::filesystem::directory_entry & entry :
			std::filesystem::recursive_directory_iterator(directory))
		{
			if(entry.is_regular_file())
				result.push_back(entry.path());
		}
	}
	else
	{
		for(const std::filesystem::directory_entry & entry :
			std::filesystem::directory_iterator(directory))
		{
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
	const std::string resource = resourcePath.generic_string();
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
	const std::filesystem::path & workDirectory,
	std::set<std::string> & seenSources
)
{
	std::vector<ResolvedAsset> result;
	for(const HighResMvp::ManifestInput & input : category.files)
	{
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
					std::filesystem::weakly_canonical(file).generic_string()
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
				continue;
			}
			if(!std::filesystem::is_regular_file(sourcePath))
				throw std::invalid_argument("Source path does not exist.");
			const std::string extension = lowerAscii(
				sourcePath.extension().string()
			);
			if(extension != ".lod" && extension != ".pac")
			{
				throw std::invalid_argument(
					"Only LOD and PAC archives support entry lookup."
				);
			}

			std::vector<unsigned char> bytes;
			std::string error;
			if(!HighResMvp::readLodEntry(
				sourcePath,
				*input.source.entry,
				bytes,
				error))
			{
				throw std::runtime_error(
					"Failed to read " + input.source.path + ":"
						+ *input.source.entry + ": " + error
				);
			}
			const std::filesystem::path temporary =
				workDirectory
				/ L"inputs"
				/ (input.id + "-" + resourcePath.filename().generic_string());
			writeBytes(temporary, bytes);

			const std::string sourceKey = "source:"
				+ lowerAscii(std::filesystem::weakly_canonical(sourcePath).generic_string())
				+ ":" + lowerAscii(resourcePath.generic_string());
			if(!seenSources.insert(sourceKey).second)
				continue;
			result.push_back(ResolvedAsset{
				&category,
				&input,
				input.id,
				temporary,
				resourcePath,
				type,
			});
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
				std::filesystem::weakly_canonical(sourcePath).generic_string()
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

		for(const std::filesystem::path & file : scanDirectory(sourcePath, input.recursive))
		{
			const std::filesystem::path relative =
				std::filesystem::relative(file, sourcePath).generic_string();
			const std::string relativeText = relative.generic_string();
			if(!input.include.empty() && !matchesAny(relativeText, input.include))
				continue;
			if(matchesAny(relativeText, input.exclude))
				continue;
			if(input.type == HighResMvp::ManifestInputType::IMAGE && !supportedImage(file))
				continue;
			if(input.type == HighResMvp::ManifestInputType::ANIMATION && !supportedAnimation(file))
				continue;

			const std::string sourceKey = "file:" + lowerAscii(
				std::filesystem::weakly_canonical(file).generic_string()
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
	int sourceBits
)
{
	if(manifest.generation.quantization.mode == QuantizationMode::NONE)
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

bool usesDiffBir(const HighResMvp::Manifest & manifest)
{
	for(const HighResMvp::ManifestCategory & category : manifest.categories)
	{
		if(category.algorithm == CategoryAlgorithm::DIFFBIR)
			return true;
		if((category.algorithm == CategoryAlgorithm::INHERIT
				|| category.algorithm == CategoryAlgorithm::SKIP)
			&& manifest.generation.pipeline.reconstruct == ReconstructMethod::DIFFBIR)
		{
			return true;
		}
	}
	return false;
}

bool usesRealEsrgan(const HighResMvp::Manifest & manifest)
{
	for(const HighResMvp::ManifestCategory & category : manifest.categories)
	{
		if(category.algorithm == CategoryAlgorithm::REALESRGAN)
			return true;
		if((category.algorithm == CategoryAlgorithm::INHERIT
				|| category.algorithm == CategoryAlgorithm::SKIP)
			&& manifest.generation.pipeline.upscale == UpscaleMethod::REALESRGAN)
		{
			return true;
		}
	}
	return false;
}

PipelinePlan makePipelinePlan(
	const HighResMvp::Manifest & manifest,
	CategoryAlgorithm categoryAlgorithm
)
{
	UpscaleMethod upscale = manifest.generation.pipeline.upscale;
	ReconstructMethod reconstruct = manifest.generation.pipeline.reconstruct;
	if(categoryAlgorithm == CategoryAlgorithm::REALESRGAN)
	{
		upscale = UpscaleMethod::REALESRGAN;
		reconstruct = ReconstructMethod::NONE;
	}
	else if(categoryAlgorithm == CategoryAlgorithm::DIFFBIR)
	{
		upscale = UpscaleMethod::NONE;
		reconstruct = ReconstructMethod::DIFFBIR;
	}

	return PipelinePlan{
		.name = categoryAlgorithm == CategoryAlgorithm::DIFFBIR
			? "diffbir-10-step-manifest"
			: "realesrgan-manifest",
		.decode = "decode.input",
		.prepare = "prepare.identity",
		.upscale = upscale == UpscaleMethod::REALESRGAN
			? "upscale.realesrgan"
			: "upscale.identity",
		.reconstruct = reconstruct == ReconstructMethod::DIFFBIR
			? "reconstruct.diffbir10"
			: "reconstruct.identity",
		.postprocess = "postprocess.identity",
		.downscale = "downscale.area",
		.encode = "encode.png",
		.commit = "commit.file",
	};
}

std::filesystem::path environmentPath(const wchar_t * name)
{
	const wchar_t * value = _wgetenv(name);
	return value == nullptr ? std::filesystem::path() : std::filesystem::path(value);
}

std::filesystem::path findDiffBirPython(
	const std::filesystem::path & diffBirDirectory
)
{
	const std::filesystem::path environmentPython =
		environmentPath(L"VCMI_DIFFBIR_PYTHON");
	if(std::filesystem::is_regular_file(environmentPython))
		return environmentPython;

	const std::vector<std::filesystem::path> candidates{
		diffBirDirectory.parent_path() / L"diffbir-env" / L"Scripts" / L"python.exe",
		diffBirDirectory / L".venv" / L"Scripts" / L"python.exe",
		diffBirDirectory / L"venv" / L"Scripts" / L"python.exe",
		diffBirDirectory / L"python.exe",
		HighResMvp::executableDirectory() / L"python.exe",
	};
	for(const std::filesystem::path & candidate : candidates)
	{
		if(std::filesystem::is_regular_file(candidate))
			return candidate;
	}

	std::vector<wchar_t> buffer(32768);
	const DWORD length = SearchPathW(
		nullptr,
		L"python.exe",
		nullptr,
		static_cast<DWORD>(buffer.size()),
		buffer.data(),
		nullptr
	);
	if(length > 0 && length < buffer.size())
		return std::filesystem::path(std::wstring(buffer.data(), length));
	return {};
}

void validateRuntimeSupport(
	const HighResMvp::Manifest & manifest,
	HighResMvp::GenerationEventSink & events
)
{
	if(manifest.generation.pipeline.upscale == UpscaleMethod::XBRZ)
	{
		warnUnsupported(
			manifest,
			events,
			"generation.pipeline.upscale=xbrz is not implemented in this build."
		);
	}
	if(manifest.generation.pipeline.reconstruct == ReconstructMethod::DIFFBIR_STABLE)
	{
		warnUnsupported(
			manifest,
			events,
			"generation.pipeline.reconstruct=diffbir-stable is not implemented in this build."
		);
	}
	if(manifest.generation.pipeline.upscale == UpscaleMethod::REALESRGAN
		&& manifest.generation.pipeline.reconstruct == ReconstructMethod::DIFFBIR)
	{
		warnUnsupported(
			manifest,
			events,
			"Real-ESRGAN followed by DiffBIR is not implemented; use category algorithm diffbir-10-step."
		);
	}
	static const std::set<CategoryAlgorithm> supportedAlgorithms{
		CategoryAlgorithm::INHERIT,
		CategoryAlgorithm::REALESRGAN,
		CategoryAlgorithm::DIFFBIR,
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
	validateManifest(manifest);
	validateRuntimeSupport(manifest, events);

	const std::filesystem::path outputDirectory =
		resolveManifestPath(manifest, manifest.output.directory);
	std::filesystem::path cacheDirectory =
		manifest.output.cacheDirectory.empty()
		? outputDirectory / L".cache"
		: resolveManifestPath(manifest, manifest.output.cacheDirectory);
	const std::filesystem::path workDirectory =
		manifest.output.workDirectory.empty()
		? outputDirectory / L".work"
		: resolveManifestPath(manifest, manifest.output.workDirectory);
	std::filesystem::create_directories(workDirectory);
	std::error_code cacheRemoveError;
	if(manifest.execution.cacheMode == CacheMode::REFRESH)
		std::filesystem::remove_all(cacheDirectory, cacheRemoveError);
	if(manifest.execution.cacheMode == CacheMode::DISABLED)
		cacheDirectory = workDirectory / L"cache-disabled";
	std::filesystem::create_directories(cacheDirectory);

	const bool needsRealEsrgan = usesRealEsrgan(manifest);
	const bool needsDiffBir = usesDiffBir(manifest);

	std::filesystem::path realEsrganPath;
	std::filesystem::path modelDirectory;
	std::wstring model;
	if(needsRealEsrgan)
	{
		realEsrganPath = overrides.realEsrganPath;
		if(realEsrganPath.empty() && !manifest.generation.realesrgan.executable.empty())
			realEsrganPath = resolveManifestPath(
				manifest,
				manifest.generation.realesrgan.executable
			);
		if(realEsrganPath.empty())
		{
			realEsrganPath = executableDirectory()
				/ L"realesrgan"
				/ L"realesrgan-ncnn-vulkan.exe";
		}
		if(!std::filesystem::is_regular_file(realEsrganPath))
			throw std::invalid_argument(
				"Real-ESRGAN executable does not exist: "
				+ wideToUtf8(realEsrganPath.wstring())
			);

		modelDirectory = overrides.modelDirectory;
		if(modelDirectory.empty() && !manifest.generation.realesrgan.modelDirectory.empty())
		{
			modelDirectory = resolveManifestPath(
				manifest,
				manifest.generation.realesrgan.modelDirectory
			);
		}
		if(modelDirectory.empty())
			modelDirectory = realEsrganPath.parent_path() / L"models";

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

	std::filesystem::path diffBirDirectory;
	std::filesystem::path diffBirPython;
	if(needsDiffBir)
	{
		diffBirDirectory = overrides.diffBirDirectory;
		if(diffBirDirectory.empty()
			&& !manifest.generation.diffbir.directory.empty())
		{
			diffBirDirectory = resolveManifestPath(
				manifest,
				manifest.generation.diffbir.directory
			);
		}
		if(diffBirDirectory.empty())
			diffBirDirectory = environmentPath(L"VCMI_DIFFBIR_DIR");
		if(diffBirDirectory.empty())
			diffBirDirectory = executableDirectory() / L"diffbir";
		if(!std::filesystem::is_regular_file(
			diffBirDirectory / L"inference.py"
		))
		{
			throw std::invalid_argument(
				"DiffBIR directory does not contain inference.py: "
				+ wideToUtf8(diffBirDirectory.wstring())
			);
		}

		diffBirPython = overrides.diffBirPython;
		if(diffBirPython.empty()
			&& !manifest.generation.diffbir.python.empty())
		{
			diffBirPython = resolveManifestPath(
				manifest,
				manifest.generation.diffbir.python
			);
		}
		if(diffBirPython.empty())
			diffBirPython = findDiffBirPython(diffBirDirectory);
		if(diffBirPython.empty())
		{
			throw std::invalid_argument(
				"Unable to locate python.exe for DiffBIR. Set VCMI_DIFFBIR_PYTHON."
			);
		}
		if(!std::filesystem::is_regular_file(diffBirPython))
		{
			throw std::invalid_argument(
				"DiffBIR Python executable does not exist: "
				+ wideToUtf8(diffBirPython.wstring())
			);
		}
	}

	auto currentConfig = std::make_shared<MvpConfig>();
	currentConfig->realEsrganExecutable = realEsrganPath;
	currentConfig->modelDirectory = modelDirectory;
	currentConfig->workDirectory = workDirectory;
	currentConfig->model = model;
	currentConfig->diffBirDirectory = diffBirDirectory;
	currentConfig->diffBirPython = diffBirPython;
	currentConfig->diffBirSteps = overrides.diffBirSteps.value_or(
		manifest.generation.diffbir.steps
	);
	currentConfig->diffBirDevice = overrides.diffBirDevice.value_or(
		manifest.generation.diffbir.device
	);
	currentConfig->diffBirPrecision = overrides.diffBirPrecision.value_or(
		manifest.generation.diffbir.precision
	);
	currentConfig->diffBirCfgScale = manifest.generation.diffbir.cfgScale;
	currentConfig->gpu = overrides.gpu.value_or(
		manifest.generation.realesrgan.gpuDevice
	);

	PipelineRegistry registry;
	registry.registerDecode(
		"decode.input",
		[currentConfig]()
		{
			return std::make_shared<InputDecodeStage>(
				currentConfig->inputPath,
				currentConfig->quantizationBits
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
	registry.registerTransform(
		PipelineSlot::Reconstruct,
		"reconstruct.diffbir10",
		[currentConfig]()
		{
			return std::make_shared<DiffBirStage>(*currentConfig);
		}
	);
	registry.registerTransform(
		PipelineSlot::Postprocess,
		"postprocess.identity",
		[]() { return std::make_shared<IdentityTransformStage>("Postprocess"); }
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
	std::filesystem::remove_all(workDirectory, removeError);
	std::filesystem::create_directories(workDirectory);

	size_t generated = 0;
	size_t skipped = 0;
	size_t failed = 0;
	size_t jobIndex = 0;
	std::set<std::string> seenSources;
	std::set<std::string> outputKeys;
	std::vector<ResolvedAsset> mappingAssets;
	std::vector<DiscoveredCategory> discoveredCategories;
	for(const ManifestCategory & category : manifest.categories)
	{
		std::vector<ResolvedAsset> assets = discoverAssets(
			manifest,
			category,
			workDirectory,
			seenSources
		);
		mappingAssets.insert(
			mappingAssets.end(),
			assets.begin(),
			assets.end()
		);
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

	size_t totalUnits = 0;
	for(const DiscoveredCategory & category : discoveredCategories)
	{
		for(const ResolvedAsset & asset : category.assets)
			totalUnits += outputScales(manifest, *asset.definition).size();
		if(category.category->pack)
			++totalUnits;
	}
	for(const ManifestMapping & mapping : manifest.mappings)
	{
		if(mapping.generic && mapping.enabled)
		{
			totalUnits += (
				mapping.scales.empty()
				? manifest.generation.scales
				: mapping.scales
			).size();
		}
	}

	const auto runAsset = [
		&currentConfig,
		&registry,
		&context,
		&events,
		&workDirectory,
		&cacheDirectory,
		&model,
		&jobIndex,
		&generated,
		&failed
	](
		const std::filesystem::path & source,
		const std::filesystem::path & output,
		int scale,
		int bits,
		const std::string & requestId,
		const PipelinePlan & plan
	)
	{
		currentConfig->inputPath = source;
		currentConfig->outputPath = output;
		currentConfig->temporaryImagePath =
			workDirectory / (L"job-" + std::to_wstring(jobIndex++) + L".x4.png");
		currentConfig->scale = scale;
		currentConfig->quantizationBits = bits;
		currentConfig->cacheDirectory =
			plan.reconstruct == "reconstruct.diffbir10"
			? cacheDirectory / (L"diffbir-10-step-x" + std::to_wstring(scale))
			: cacheDirectory / model;

		Result<PipelineRecipe> built = registry.build(plan);
		if(!built)
		{
			events.report(GenerationEvent{
				GenerationEventKind::ERROR_MESSAGE,
				built.error().stage,
				requestId,
				built.error().message,
			});
			++failed;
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
			++generated;
			events.report(GenerationEvent{
				GenerationEventKind::RESOURCE_GENERATED,
				"Commit",
				requestId,
				{},
				1,
				1,
				scale,
				std::nullopt,
				output.generic_string(),
			});
			return true;
		}
		++failed;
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
	const auto reportCompletedUnit = [
		&events,
		&completedUnits,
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
	};

	std::map<
		std::pair<std::string, std::string>,
		const ResolvedAsset *
	> assetsById;
	std::map<std::string, const ManifestCategory *> categoriesById;
	for(const ManifestCategory & category : manifest.categories)
		categoriesById.emplace(category.id, &category);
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

	const std::filesystem::path mappingContentRoot =
		outputDirectory / HighResMvp::pathFromUtf8(manifest.output.contentDirectory);
	std::filesystem::create_directories(mappingContentRoot);

	struct MappingAnimationOutput
	{
		std::filesystem::path layout;
		std::filesystem::path defFile;
		std::map<size_t, std::map<size_t, std::filesystem::path>> frames;
	};
	std::map<std::string, MappingAnimationOutput> mappingAnimations;

	for(const ManifestMapping & mapping : manifest.mappings)
	{
		if(!mapping.generic || !mapping.enabled)
			continue;
		if(mapping.sources.empty())
		{
			++failed;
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
		for(const ManifestMappingSource & source : mapping.sources)
		{
			const auto asset = assetsById.find(
				std::pair{source.category, source.file}
			);
			if(asset == assetsById.end())
			{
				throw std::invalid_argument(
					"Mapping source '" + source.category + "/"
					+ source.file + "' was not discovered."
				);
			}
			sources.push_back(asset->second);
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
		const std::vector<int> scales =
			mapping.scales.empty() ? manifest.generation.scales : mapping.scales;
		const bool animationTarget = mappingTargetIsAnimation(mapping, firstSource);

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
				|| !HighResMvp::decodeDefFile(
					firstSource.source,
					sourceAnimation,
					error
				))
			{
				++failed;
				events.report(GenerationEvent{
					GenerationEventKind::ERROR_MESSAGE,
					"Mapping",
					mapping.id,
					"Animation resource mapping requires an animation source: "
						+ error,
				});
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
			++failed;
			events.report(GenerationEvent{
				GenerationEventKind::ERROR_MESSAGE,
				"Mapping",
				mapping.id,
				"Mapping did not resolve any target frames.",
			});
			if(!manifest.execution.continueOnError)
				break;
			continue;
		}

		for(const int scale : scales)
		{
			if(cancellation.isCancelled())
				break;
			const std::filesystem::path animationRoot =
				mappingContentRoot / animationScaleRoot(scale);
			const std::filesystem::path animationBase = animationResourceBase(
				HighResMvp::pathFromUtf8(mapping.target.resourceId)
			);
			const std::string animationKey =
				mapping.target.resourceId + "#" + std::to_string(scale);
			MappingAnimationOutput * animationOutput = nullptr;
			if(animationTarget)
			{
				auto & output = mappingAnimations[animationKey];
				if(output.layout.empty())
				{
					output.layout =
						animationRoot / (animationBase.generic_wstring() + L".JSON");
					output.defFile = HighResMvp::pathFromUtf8(
						mapping.target.resourceId
					);
					const std::string layoutKey =
						output.layout.lexically_normal().generic_string();
					if(!outputKeys.insert(layoutKey).second)
					{
						throw std::invalid_argument(
							"Duplicate animation layout path: "
							+ output.layout.generic_string()
						);
					}
				}
				animationOutput = &output;
			}

			bool mappingFailed = false;
			for(const FrameReference & targetFrame : targetFrames)
			{
				if(cancellation.isCancelled())
					break;
				std::vector<HighResMvp::MappingLayer> layers;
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

					HighResMvp::DecodedImage sourceImage;
					std::string error;
					if(!loadAssetFrame(
						sourceAsset,
						sourceFrame,
						sourceImage,
						error
					))
					{
						++failed;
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

				HighResMvp::DecodedImage mappedImage;
				std::string error;
				if(!HighResMvp::processMappingLayers(
					mapping,
					std::move(layers),
					mappedImage,
					error
				))
				{
					++failed;
					events.report(GenerationEvent{
						GenerationEventKind::ERROR_MESSAGE,
						"Mapping",
						mapping.id,
						error,
					});
					mappingFailed = true;
					break;
				}

				const std::filesystem::path temporaryFrame =
					workDirectory
					/ (L"mapping-" + std::to_wstring(jobIndex++) + L".png");
				if(!HighResMvp::writePngFile(
					temporaryFrame,
					mappedImage.pixels,
					mappedImage.width,
					mappedImage.height,
					manifest.generation.quantization.mode == QuantizationMode::NONE
						? 8
						: mappedImage.quantizationBits,
					error
				))
				{
					++failed;
					events.report(GenerationEvent{
						GenerationEventKind::ERROR_MESSAGE,
						"Mapping",
						mapping.id,
						error,
					});
					mappingFailed = true;
					break;
				}

				std::filesystem::path output;
				if(animationTarget)
				{
					output =
						animationRoot
						/ animationBase
						/ animationFrameName(targetFrame.first, targetFrame.second);
				}
				else
				{
					output =
						mappingContentRoot
						/ imageOutputFile(
							HighResMvp::pathFromUtf8(
								mapping.target.resourceId
							),
							scale
						);
				}
				const std::string outputKey =
					output.lexically_normal().generic_string();
				if(!outputKeys.insert(outputKey).second)
				{
					throw std::invalid_argument(
						"Duplicate output path: " + output.generic_string()
					);
				}
				const bool precomposed =
					mapping.processing.algorithm == "precomposed";
				bool mapped = false;
				if(precomposed)
				{
					std::error_code copyError;
					std::filesystem::create_directories(
						output.parent_path(),
						copyError
					);
					if(!copyError)
					{
						std::filesystem::copy_file(
							temporaryFrame,
							output,
							std::filesystem::copy_options::overwrite_existing,
							copyError
						);
					}
					if(copyError)
					{
						++failed;
						events.report(GenerationEvent{
							GenerationEventKind::ERROR_MESSAGE,
							"Commit",
							mapping.id,
							copyError.message(),
						});
					}
					else
					{
						++generated;
						events.report(GenerationEvent{
							GenerationEventKind::RESOURCE_GENERATED,
							"Commit",
							mapping.id.empty()
								? mapping.target.resourceId
								: mapping.id,
							{},
							1,
							1,
							scale,
							std::nullopt,
							output.generic_string(),
						});
						mapped = true;
					}
				}
				else
				{
					mapped = runAsset(
						temporaryFrame,
						output,
						scale,
						quantizationBits(manifest, mappedImage.quantizationBits),
						mapping.id.empty()
							? mapping.target.resourceId
							: mapping.id,
						mappingPlan
					);
				}
				if(!mapped)
				{
					mappingFailed = true;
					if(!manifest.execution.continueOnError)
						break;
				}
				if(animationOutput)
				{
					animationOutput->frames[targetFrame.first][targetFrame.second] =
						output;
				}
			}

			if(mappingFailed && !manifest.execution.continueOnError)
				break;
			reportCompletedUnit(
				mapping.id.empty() ? mapping.target.resourceId : mapping.id,
				scale
			);
		}
		if(cancellation.isCancelled())
			break;
	}

	if(manifest.generation.animations.writeLayouts)
	{
		for(const auto & [key, output] : mappingAnimations)
		{
			(void)key;
			writeSparseAnimationLayout(
				output.layout,
				output.defFile,
				output.frames
			);
		}
	}

	for(const DiscoveredCategory & discoveredCategory : discoveredCategories)
	{
		if(cancellation.isCancelled())
			break;
		const ManifestCategory & category = *discoveredCategory.category;

		std::filesystem::path stageDirectory;
		std::filesystem::path contentRoot;
		if(category.pack)
		{
			stageDirectory =
				workDirectory / (L"category-" + std::to_wstring(jobIndex++));
			std::filesystem::remove_all(stageDirectory, removeError);
			std::filesystem::create_directories(stageDirectory);
			contentRoot = category.outputDirectory.empty()
				? stageDirectory
				: stageDirectory / HighResMvp::pathFromUtf8(category.outputDirectory);
		}
		else
		{
			contentRoot =
				outputDirectory
				/ HighResMvp::pathFromUtf8(manifest.output.contentDirectory)
				/ HighResMvp::pathFromUtf8(category.outputDirectory);
		}
		std::filesystem::create_directories(contentRoot);
		const PipelinePlan categoryPlan = makePipelinePlan(
			manifest,
			category.algorithm
		);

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
				DecodedImage sourceInfo;
				std::string error;
				if(!decodeImage(asset.source, sourceInfo, error))
				{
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
				for(const int scale : scales)
				{
					if(cancellation.isCancelled())
						break;
					const ManifestMapping * mapping = findResourceMapping(
						manifest,
						asset,
						scale
					);
					std::filesystem::path relativeOutput;
					if(mapping != nullptr)
					{
						relativeOutput = imageOutputFile(
							HighResMvp::pathFromUtf8(mapping->target.resourceId),
							scale
						);
					}
					else if(!asset.definition->output.empty())
					{
						if(scales.size() > 1
							&& !containsScaleToken(asset.definition->output))
						{
							throw std::invalid_argument(
								"File '" + asset.definition->id
								+ "' needs a {scale} token in output for multiple scales."
							);
						}
						relativeOutput = checkedRelativeOutput(
							replaceScaleToken(asset.definition->output, scale)
						);
					}
					else
					{
						relativeOutput = imageOutputFile(asset.resourcePath, scale);
					}

					const std::filesystem::path output = contentRoot / relativeOutput;
					const std::string outputKey = output.lexically_normal().generic_string();
					if(!outputKeys.insert(outputKey).second)
						throw std::invalid_argument(
							"Duplicate output path: " + output.generic_string()
						);
					if(!overrides.force
						&& !manifest.output.overwrite
						&& manifest.output.resume
						&& outputComplete(output, scale, asset.source))
					{
						++skipped;
						events.report(GenerationEvent{
							GenerationEventKind::SKIPPED,
							"Resume",
							asset.runtimeId,
							"outputComplete",
							0,
							0,
							scale,
							std::nullopt,
							output.generic_string(),
						});
						reportCompletedUnit(asset.runtimeId, scale);
						continue;
					}
					const bool generatedOutput = runAsset(
						asset.source,
						output,
						scale,
						quantizationBits(manifest, sourceInfo.quantizationBits),
						asset.runtimeId + " x" + std::to_string(scale),
						categoryPlan
					);
					if(cancellation.isCancelled())
						break;
					reportCompletedUnit(asset.runtimeId, scale);
					if(!generatedOutput)
					{
						if(!manifest.execution.continueOnError)
							break;
					}
				}
			}
			else
			{
				DefAnimation animation;
				std::string error;
				if(!decodeDefFile(asset.source, animation, error))
				{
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

				for(const int scale : scales)
				{
					if(cancellation.isCancelled())
						break;
					const ManifestMapping * resourceMapping = findResourceMapping(
						manifest,
						asset,
						scale
					);
					std::filesystem::path base;
					if(resourceMapping != nullptr)
						base = animationResourceBase(
							HighResMvp::pathFromUtf8(
								resourceMapping->target.resourceId
							)
						);
					else if(!asset.definition->output.empty())
						base = animationResourceBase(
							HighResMvp::pathFromUtf8(
								replaceScaleToken(asset.definition->output, scale)
							)
						);
					else
						base = animationResourceBase(asset.resourcePath);

					const std::filesystem::path scaleRoot =
						contentRoot / animationScaleRoot(scale);
					const std::filesystem::path frameRoot = scaleRoot / base;
					const std::filesystem::path layoutPath =
						scaleRoot / (base.generic_wstring() + L".JSON");
					const std::string layoutKey =
						layoutPath.lexically_normal().generic_string();
					if(!outputKeys.insert(layoutKey).second)
						throw std::invalid_argument(
							"Duplicate animation layout path: "
							+ layoutPath.generic_string()
						);

					std::map<size_t, std::vector<std::filesystem::path>> frameFiles;
					bool animationFailed = false;
					for(const auto & [groupIndex, frames] : animation.groups)
					{
						for(size_t frameIndex = 0; frameIndex < frames.size(); ++frameIndex)
						{
							const DefFrame & frame = frames[frameIndex];
							const std::filesystem::path temporaryFrame =
								workDirectory
								/ (L"def-" + std::to_wstring(jobIndex++)
									+ L"-" + std::to_wstring(groupIndex)
									+ L"-" + std::to_wstring(frameIndex)
									+ L".png");
							if(!writePngFile(
								temporaryFrame,
								frame.pixels,
								frame.width,
								frame.height,
								quantizationBits(manifest, 5),
								error))
							{
								++failed;
								events.report(GenerationEvent{
									GenerationEventKind::ERROR_MESSAGE,
									"Decode",
									asset.runtimeId,
									error,
									0,
									0,
									scale,
								});
								animationFailed = true;
								break;
							}

							std::filesystem::path frameOutput =
								frameRoot / animationFrameName(groupIndex, frameIndex);
							const ManifestMapping * frameMapping = findFrameMapping(
								manifest,
								asset,
								groupIndex,
								frameIndex,
								scale
							);
							if(frameMapping != nullptr)
							{
								frameOutput = contentRoot / imageOutputFile(
									HighResMvp::pathFromUtf8(
										frameMapping->target.resourceId
									),
									scale
								);
							}
							const std::string frameKey =
								frameOutput.lexically_normal().generic_string();
							if(!outputKeys.insert(frameKey).second)
								throw std::invalid_argument(
									"Duplicate frame output path: "
									+ frameOutput.generic_string()
								);

							if(overrides.force
								|| manifest.output.overwrite
								|| !manifest.output.resume
								|| !outputComplete(frameOutput, scale, temporaryFrame))
							{
								if(!runAsset(
									temporaryFrame,
									frameOutput,
									scale,
									quantizationBits(manifest, 5),
									asset.runtimeId
										+ " group " + std::to_string(groupIndex)
										+ " frame " + std::to_string(frameIndex)
										+ " x" + std::to_string(scale),
									categoryPlan
								))
								{
									animationFailed = true;
									if(!manifest.execution.continueOnError)
										break;
								}
							}
							else
							{
								++skipped;
								events.report(GenerationEvent{
									GenerationEventKind::SKIPPED,
									"Resume",
									asset.runtimeId,
									"outputComplete",
									0,
									0,
									scale,
									std::nullopt,
									frameOutput.generic_string(),
								});
							}
							frameFiles[groupIndex].push_back(frameOutput);
						}
						if(animationFailed)
							break;
					}
					if(!animationFailed && manifest.generation.animations.writeLayouts)
					{
						writeAnimationLayout(
							layoutPath,
							HighResMvp::pathFromUtf8(
								asset.resourcePath.generic_string()
							),
							frameFiles
						);
					}
					if(!cancellation.isCancelled())
						reportCompletedUnit(asset.runtimeId, scale);
					if(animationFailed
						&& !manifest.execution.continueOnError)
						break;
				}
			}
		}

		if(category.pack && !cancellation.isCancelled())
		{
			std::vector<ZipEntry> entries;
			for(const std::filesystem::path & file : scanDirectory(stageDirectory, true))
			{
				const std::filesystem::path relative =
					std::filesystem::relative(file, stageDirectory);
				std::ifstream input(file, std::ios::binary);
				ZipEntry entry;
				entry.path = relative.generic_string();
				entry.bytes.assign(
					std::istreambuf_iterator<char>(input),
					std::istreambuf_iterator<char>()
				);
				entries.push_back(std::move(entry));
			}
			std::string zipError;
			const std::filesystem::path packPath =
				outputDirectory
					/ HighResMvp::pathFromUtf8(category.pack->path);
			if(!writeDeterministicZip(packPath, std::move(entries), zipError))
			{
				++failed;
				events.report(GenerationEvent{
					GenerationEventKind::ERROR_MESSAGE,
					"Pack",
					category.id,
					"Failed to write pack " + category.pack->path + ": " + zipError,
				});
			}
			reportCompletedUnit(category.id, 0, "Pack");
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

	writeModJson(outputDirectory, manifest.output.mod);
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
