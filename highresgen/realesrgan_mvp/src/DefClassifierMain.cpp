/*
 * DefClassifierMain.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "DefAnimationClassifier.h"
#include "PathUtils.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
std::string jsonEscape(const std::string & value)
{
	std::string result;
	result.reserve(value.size() + 8);
	for(const char character : value)
	{
		switch(character)
		{
		case '\\':
			result += "\\\\";
			break;
		case '"':
			result += "\\\"";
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
			result += character;
			break;
		}
	}
	return result;
}

void printUsage()
{
	std::cout
		<< "Usage:\n"
		<< "  highres_def_classifier --input <file-or-directory> [--json]\n\n"
		<< "Options:\n"
		<< "  --input <path>  DEF file or directory scanned recursively.\n"
		<< "  --json          Emit one JSON object per DEF.\n"
		<< "  --self-test     Run synthetic classifier checks.\n";
}

HighResMvp::DefFrame solidFrame(
	uint32_t width,
	uint32_t height,
	uint8_t red,
	uint8_t green,
	uint8_t blue
)
{
	HighResMvp::DefFrame frame;
	frame.width = width;
	frame.height = height;
	frame.pixels.resize(static_cast<size_t>(width) * height * 4);
	for(size_t pixel = 0; pixel < static_cast<size_t>(width) * height; ++pixel)
	{
		frame.pixels[pixel * 4 + 0] = red;
		frame.pixels[pixel * 4 + 1] = green;
		frame.pixels[pixel * 4 + 2] = blue;
		frame.pixels[pixel * 4 + 3] = 255;
	}
	return frame;
}

HighResMvp::DefFrame movingSquareFrame(uint32_t offset)
{
	constexpr uint32_t width = 24;
	constexpr uint32_t height = 24;
	HighResMvp::DefFrame frame;
	frame.width = width;
	frame.height = height;
	frame.pixels.assign(width * height * 4, 0);
	for(uint32_t y = 7; y < 15; ++y)
	{
		for(uint32_t x = 0; x < 8; ++x)
		{
			const size_t offsetBytes =
				(y * width + 3 + offset + x) * 4;
			frame.pixels[offsetBytes + 0] = 255;
			frame.pixels[offsetBytes + 1] = 80;
			frame.pixels[offsetBytes + 2] = 20;
			frame.pixels[offsetBytes + 3] = 255;
		}
	}
	return frame;
}

int selfTest()
{
	HighResMvp::DefAnimation single;
	single.groups[0].push_back(solidFrame(24, 24, 255, 0, 0));
	if(HighResMvp::classifyDefAnimation(single).kind
		!= HighResMvp::DefAnimationKind::SINGLE_FRAME)
		throw std::runtime_error("Single-frame DEF was not detected.");

	HighResMvp::DefAnimation animation;
	for(uint32_t frame = 0; frame < 8; ++frame)
		animation.groups[0].push_back(movingSquareFrame(frame));
	if(!HighResMvp::classifyDefAnimation(animation).animation)
		throw std::runtime_error("Continuous animation was not detected.");

	HighResMvp::DefAnimation collection;
	const std::array<std::array<uint8_t, 3>, 8> collectionColors{{
		{{255, 0, 0}},
		{{0, 255, 0}},
		{{0, 0, 255}},
		{{255, 255, 0}},
		{{255, 0, 255}},
		{{0, 255, 255}},
		{{255, 255, 255}},
		{{32, 32, 32}},
	}};
	for(uint32_t frame = 0; frame < 8; ++frame)
	{
		collection.groups[0].push_back(solidFrame(
			24,
			24,
			collectionColors[frame][0],
			collectionColors[frame][1],
			collectionColors[frame][2]
		));
	}
	if(HighResMvp::classifyDefAnimation(collection).animation)
		throw std::runtime_error("Packed image collection was not detected.");

	HighResMvp::DefAnimation multiGroup;
	multiGroup.groups[0] = animation.groups[0];
	multiGroup.groups[1] = animation.groups[0];
	if(!HighResMvp::classifyDefAnimation(multiGroup).animation)
		throw std::runtime_error("Multi-group animation was not detected.");

	HighResMvp::DefAnimation packedGroups;
	for(uint32_t group = 0; group < 2; ++group)
	{
		const HighResMvp::DefFrame repeatedFrame =
			solidFrame(24, 24, static_cast<uint8_t>(group * 120), 80, 40);
		for(uint32_t frame = 0; frame < 4; ++frame)
			packedGroups.groups[group].push_back(repeatedFrame);
	}
	if(HighResMvp::classifyDefAnimation(packedGroups).animation)
		throw std::runtime_error("Repeated multi-group images were not detected.");

	auto makeButtonFrame = [](int shiftX, int shiftY, bool invertBevel, uint8_t shade)
	{
		constexpr uint32_t width = 46;
		constexpr uint32_t height = 24;
		HighResMvp::DefFrame frame;
		frame.width = width;
		frame.height = height;
		frame.pixels.resize(width * height * 4);
		for(uint32_t y = 0; y < height; ++y)
		{
			for(uint32_t x = 0; x < width; ++x)
			{
				const size_t offset = (y * width + x) * 4;
				uint8_t value = shade;
				const bool topLeftEdge = y < 2 || x < 2;
				const bool bottomRightEdge = y + 2 >= height || x + 2 >= width;
				if(topLeftEdge)
					value = invertBevel ? 40 : 230;
				else if(bottomRightEdge)
					value = invertBevel ? 230 : 40;
				else
				{
					const int ix = static_cast<int>(x) - shiftX;
					const int iy = static_cast<int>(y) - shiftY;
					if(ix >= 10 && ix < 36 && iy >= 7 && iy < 17 && ((ix + iy) % 4 < 2))
						value = static_cast<uint8_t>(std::min(255, int(shade) + 70));
				}
				frame.pixels[offset + 0] = value;
				frame.pixels[offset + 1] = value;
				frame.pixels[offset + 2] = value;
				frame.pixels[offset + 3] = 255;
			}
		}
		return frame;
	};
	HighResMvp::DefAnimation button;
	button.defType = 0x47;
	button.groups[0].push_back(makeButtonFrame(0, 0, false, 110));
	button.groups[0].push_back(makeButtonFrame(1, 1, true, 100));
	button.groups[0].push_back(makeButtonFrame(0, 0, false, 130));
	if(!HighResMvp::classifyDefAnimation(button).animation)
		throw std::runtime_error("Button state animation was not detected.");

	HighResMvp::DefAnimation terrainAtlas;
	terrainAtlas.defType = 0x45;
	terrainAtlas.groups[0] = animation.groups[0];
	if(HighResMvp::classifyDefAnimation(terrainAtlas).animation)
		throw std::runtime_error("Terrain tile atlas was misclassified as animation.");

	std::cout << "[PASS] DEF animation classifier self-test\n";
	return 0;
}

int classify(const std::filesystem::path & input, bool json)
{
	std::vector<std::filesystem::path> files;
	if(std::filesystem::is_directory(input))
	{
		for(const std::filesystem::directory_entry & entry :
			std::filesystem::recursive_directory_iterator(input))
		{
			std::string extension =
				HighResMvp::pathToUtf8(entry.path().extension());
			std::transform(
				extension.begin(),
				extension.end(),
				extension.begin(),
				[](unsigned char character)
				{
					return static_cast<char>(std::tolower(character));
				}
			);
			if(
				entry.is_regular_file()
				&& extension == ".def"
			)
			{
				files.push_back(entry.path());
			}
		}
		std::sort(files.begin(), files.end());
	}
	else
	{
		files.push_back(input);
	}

	int failures = 0;
	for(const std::filesystem::path & file : files)
	{
		std::string error;
		const HighResMvp::DefAnimationClassification classification =
			HighResMvp::classifyDefAnimationFile(file, error);
		if(classification.kind == HighResMvp::DefAnimationKind::INVALID)
		{
			++failures;
			std::cerr
				<< HighResMvp::pathToUtf8(file)
				<< ": " << error << '\n';
			continue;
		}

		const std::string path = HighResMvp::pathToUtf8(file);
		if(json)
		{
			std::cout
				<< "{\"path\":\"" << jsonEscape(path) << "\""
				<< ",\"kind\":\"" << HighResMvp::defAnimationKindName(classification.kind) << "\""
				<< ",\"animation\":" << (classification.animation ? "true" : "false")
				<< ",\"frames\":" << classification.frameCount
				<< ",\"groups\":" << classification.groupCount
				<< ",\"animatedGroups\":" << classification.animatedGroupCount
				<< ",\"cuts\":" << classification.cutCount
				<< ",\"uniqueFrames\":" << classification.uniqueFrameCount
				<< ",\"adjacentDifference\":" << classification.adjacentDifference
				<< ",\"secondStepDifference\":" << classification.secondStepDifference
				<< ",\"temporalProgression\":" << classification.temporalProgression
				<< ",\"edgeCoherence\":" << classification.edgeCoherence
				<< ",\"shapeCoherence\":" << classification.shapeCoherence
				<< ",\"longestRunRatio\":" << classification.longestRunRatio
				<< ",\"interiorSimilarity\":" << classification.interiorSimilarity
				<< ",\"minInteriorSimilarity\":" << classification.minInteriorSimilarity
				<< ",\"reason\":\"" << classification.reason << "\"}\n";
		}
		else
		{
			std::cout
				<< path << '\t'
				<< HighResMvp::defAnimationKindName(classification.kind) << '\t'
				<< classification.frameCount << '\t'
				<< classification.groupCount << '\t'
				<< classification.temporalProgression << '\t'
				<< classification.edgeCoherence << '\t'
				<< classification.shapeCoherence << '\t'
				<< classification.cutCount << '\t'
				<< classification.longestRunRatio << '\t'
				<< classification.reason << '\n';
		}
	}
	return failures == 0 ? 0 : 1;
}
}

int wmain(int argc, wchar_t ** argv)
{
	std::filesystem::path input;
	bool json = false;
	bool runSelfTest = false;
	try
	{
		for(int index = 1; index < argc; ++index)
		{
			const std::wstring argument = argv[index];
			if(argument == L"--help" || argument == L"-h")
			{
				printUsage();
				return 0;
			}
			if(argument == L"--json")
			{
				json = true;
				continue;
			}
			if(argument == L"--self-test")
			{
				runSelfTest = true;
				continue;
			}
			if(argument == L"--input" || argument == L"-i")
			{
				if(index + 1 >= argc)
					throw std::invalid_argument("Missing value for --input.");
				input = argv[++index];
				continue;
			}
			if(input.empty() && argument.rfind(L"-", 0) != 0)
			{
				input = argument;
				continue;
			}
			throw std::invalid_argument(
				"Unknown argument: " + HighResMvp::pathToUtf8(argument) + "."
			);
		}
		if(runSelfTest)
			return selfTest();
		if(input.empty())
		{
			printUsage();
			return 2;
		}
		return classify(input, json);
	}
	catch(const std::exception & exception)
	{
		std::cerr << exception.what() << '\n';
		return 2;
	}
}
