/*
 * CoreMain.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "ImageCodec.h"
#include "ControlPipeWorker.h"
#include "DefCodec.h"
#include "ManifestCodec.h"
#include "ManifestRunner.h"
#include "MvpStages.h"
#include "RealEsrganProcess.h"
#include "WorkerProtocol.h"

#include "highresgen/pipeline/PipelineRegistry.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cwctype>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace
{
using namespace HighResPipeline;

std::atomic<CancellationToken *> activeCancellation = nullptr;

BOOL WINAPI consoleControlHandler(DWORD controlType)
{
	if(controlType != CTRL_C_EVENT && controlType != CTRL_BREAK_EVENT)
		return FALSE;
	CancellationToken * cancellation = activeCancellation.load(std::memory_order_acquire);
	if(cancellation == nullptr)
		return FALSE;
	cancellation->cancel();
	return TRUE;
}

class CancellationHandlerScope
{
public:
	explicit CancellationHandlerScope(CancellationToken & cancellation)
	{
		activeCancellation.store(&cancellation, std::memory_order_release);
		if(!SetConsoleCtrlHandler(consoleControlHandler, TRUE))
		{
			activeCancellation.store(nullptr, std::memory_order_release);
			throw std::runtime_error("Failed to install the cancellation handler.");
		}
	}

	~CancellationHandlerScope()
	{
		SetConsoleCtrlHandler(consoleControlHandler, FALSE);
		activeCancellation.store(nullptr, std::memory_order_release);
	}

private:
};

class ConsoleProgressSink final : public ProgressSink
{
public:
	void report(const ProgressEvent & event) override
	{
		std::lock_guard lock(mutex);
		std::cout
			<< '[' << event.stage << "] "
			<< event.assetId << ' '
			<< event.completed << '/' << event.total
			<< '\n';
	}

private:
	std::mutex mutex;
};

class JsonGenerationEventSink final : public HighResMvp::GenerationEventSink
{
public:
	void report(const HighResMvp::GenerationEvent & event) override
	{
		std::lock_guard lock(mutex);
		std::cout << HighResMvp::generationEventToJson(event) << '\n';
		std::cout.flush();
	}

private:
	std::mutex mutex;
};

struct CliOptions
{
	std::vector<std::filesystem::path> inputPaths;
	std::filesystem::path manifestPath;
	std::wstring controlPipeName;
	std::filesystem::path outputModPath;
	std::filesystem::path realEsrganPath;
	std::filesystem::path modelDirectory;
	std::filesystem::path diffBirDirectory;
	std::filesystem::path diffBirPython;
	std::vector<int> scales;
	std::wstring model = L"realesrgan-x4plus";
	std::string diffBirDevice = "cuda";
	std::string diffBirPrecision = "fp32";
	int gpu = -1;
	int diffBirSteps = 10;
	bool modelSpecified = false;
	bool gpuSpecified = false;
	bool diffBirStepsSpecified = false;
	bool diffBirDeviceSpecified = false;
	bool diffBirPrecisionSpecified = false;
	bool progressJson = false;
	bool force = false;
	bool help = false;
};

void printUsage()
{
	std::cout
		<< "Usage:\n"
		<< "  highres_realesrgan_core --manifest <manifest.json>\n"
		<< "  highres_realesrgan_core --control-pipe <pipe-name>\n"
		<< "  highres_realesrgan_core --input <file-or-directory> [--input ...]\n"
		<< "                          --output-mod <directory>\n"
		<< "                          [--scales 2,3,4] [options]\n\n"
		<< "Options:\n"
		<< "  --manifest <path>       Run a versioned JSON generation manifest.\n"
		<< "  --control-pipe <name>   Run a job submitted over a duplex named pipe.\n"
		<< "  --scales <list>         Comma-separated scales. Default: 2,3,4.\n"
		<< "  --model <name>          Real-ESRGAN X4 model name.\n"
		<< "  --model-dir <path>      Directory containing Real-ESRGAN models.\n"
		<< "  --gpu <index>           Vulkan GPU index.\n"
		<< "  --realesrgan <path>     Path to realesrgan-ncnn-vulkan.exe.\n"
		<< "  --diffbir <path>        DiffBIR directory containing inference.py.\n"
		<< "  --diffbir-python <path> Python executable for DiffBIR.\n"
		<< "  --diffbir-steps <n>     DiffBIR sampling steps. Default: 10.\n"
		<< "  --diffbir-device <name> DiffBIR device: cuda, cpu, or mps. Default: cuda.\n"
		<< "  --diffbir-precision <p> DiffBIR precision: fp32, fp16, or bf16. Default: fp32.\n"
		<< "  --progress-json         Write manifest progress as JSON lines.\n"
		<< "  --force                 Regenerate outputs that already exist.\n"
		<< "  --help                  Show this help.\n";
}

int parseInteger(const std::wstring & value, const char * option)
{
	try
	{
		size_t parsed = 0;
		const int result = std::stoi(value, &parsed);
		if(parsed != value.size())
			throw std::invalid_argument("Trailing characters.");
		return result;
	}
	catch(const std::exception &)
	{
		throw std::invalid_argument(std::string("Invalid value for ") + option + ".");
	}
}

std::vector<int> parseScales(const std::wstring & value)
{
	std::vector<int> scales;
	size_t start = 0;
	while(start <= value.size())
	{
		const size_t separator = value.find(L',', start);
		const std::wstring item =
			separator == std::wstring::npos
			? value.substr(start)
			: value.substr(start, separator - start);
		const int scale = parseInteger(item, "--scales");
		if(scale < 2 || scale > 4)
			throw std::invalid_argument("--scales accepts only 2, 3, and 4.");
		scales.push_back(scale);
		if(separator == std::wstring::npos)
			break;
		start = separator + 1;
	}
	std::sort(scales.begin(), scales.end());
	scales.erase(std::unique(scales.begin(), scales.end()), scales.end());
	return scales;
}

CliOptions parseArguments(int argumentCount, wchar_t ** arguments)
{
	CliOptions options;
	options.scales = {2, 3, 4};
	for(int index = 1; index < argumentCount; ++index)
	{
		const std::wstring argument = arguments[index];
		const auto requireValue = [&]() -> std::wstring
		{
			if(index + 1 >= argumentCount)
				throw std::invalid_argument("Missing option value.");
			return arguments[++index];
		};

		if(argument == L"--help" || argument == L"-h")
			options.help = true;
		else if(argument == L"--input" || argument == L"-i")
			options.inputPaths.push_back(requireValue());
		else if(argument == L"--manifest")
			options.manifestPath = requireValue();
		else if(argument == L"--control-pipe")
			options.controlPipeName = requireValue();
		else if(argument == L"--output-mod" || argument == L"-o")
			options.outputModPath = requireValue();
		else if(argument == L"--scales")
			options.scales = parseScales(requireValue());
		else if(argument == L"--model")
		{
			options.model = requireValue();
			options.modelSpecified = true;
		}
		else if(argument == L"--model-dir")
			options.modelDirectory = requireValue();
		else if(argument == L"--gpu" || argument == L"-g")
		{
			options.gpu = parseInteger(requireValue(), "--gpu");
			options.gpuSpecified = true;
		}
		else if(argument == L"--realesrgan")
			options.realEsrganPath = requireValue();
		else if(argument == L"--diffbir")
			options.diffBirDirectory = requireValue();
		else if(argument == L"--diffbir-python")
			options.diffBirPython = requireValue();
		else if(argument == L"--diffbir-steps")
		{
			options.diffBirSteps = parseInteger(
				requireValue(),
				"--diffbir-steps"
			);
			options.diffBirStepsSpecified = true;
		}
		else if(argument == L"--diffbir-device")
		{
			options.diffBirDevice = HighResMvp::wideToUtf8(requireValue());
			options.diffBirDeviceSpecified = true;
		}
		else if(argument == L"--diffbir-precision")
		{
			options.diffBirPrecision = HighResMvp::wideToUtf8(requireValue());
			options.diffBirPrecisionSpecified = true;
		}
		else if(argument == L"--progress-json")
			options.progressJson = true;
		else if(argument == L"--force")
			options.force = true;
		else
			throw std::invalid_argument(
				"Unknown argument: " + HighResMvp::wideToUtf8(argument) + "."
			);
	}
	return options;
}

std::wstring toLower(std::wstring value)
{
	for(wchar_t & character : value)
		character = static_cast<wchar_t>(std::towlower(character));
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
	return extensions.contains(toLower(path.extension().wstring()));
}

struct InputAsset
{
	std::filesystem::path source;
	std::filesystem::path relative;
};

struct InputSet
{
	std::vector<InputAsset> images;
	std::vector<InputAsset> defs;
};

InputSet collectInputs(const std::vector<std::filesystem::path> & inputs)
{
	InputSet result;
	std::set<std::filesystem::path> seenImages;
	std::set<std::filesystem::path> seenDefs;

	for(const std::filesystem::path & input : inputs)
	{
		if(std::filesystem::is_regular_file(input))
		{
			const std::wstring extension = toLower(input.extension().wstring());
			if(supportedImage(input))
			{
				if(seenImages.insert(input).second)
					result.images.push_back(InputAsset{input, input.filename()});
			}
			else if(extension == L".def")
			{
				if(seenDefs.insert(input).second)
					result.defs.push_back(InputAsset{input, input.filename()});
			}
			else
			{
				throw std::invalid_argument(
					"Unsupported input file: " + HighResMvp::wideToUtf8(input.wstring())
				);
			}
			continue;
		}
		if(!std::filesystem::is_directory(input))
			throw std::invalid_argument("Input path does not exist.");

		for(const std::filesystem::directory_entry & entry :
			std::filesystem::recursive_directory_iterator(input))
		{
			if(!entry.is_regular_file())
				continue;

			const std::filesystem::path relative =
				std::filesystem::relative(entry.path(), input);
			const std::wstring extension = toLower(entry.path().extension().wstring());
			if(supportedImage(entry.path()))
			{
				if(seenImages.insert(entry.path()).second)
					result.images.push_back(InputAsset{entry.path(), relative});
			}
			else if(extension == L".def")
			{
				if(seenDefs.insert(entry.path()).second)
					result.defs.push_back(InputAsset{entry.path(), relative});
			}
		}
	}

	const auto sortAssets = [](std::vector<InputAsset> & assets)
	{
		std::sort(
			assets.begin(),
			assets.end(),
			[](const InputAsset & left, const InputAsset & right)
			{
				return left.relative.generic_wstring() < right.relative.generic_wstring();
			}
		);
	};
	sortAssets(result.images);
	sortAssets(result.defs);
	return result;
}

std::wstring animationFrameName(size_t group, size_t frame)
{
	wchar_t buffer[32]{};
	swprintf_s(buffer, L"%03zu_%05zu.PNG", group, frame);
	return buffer;
}

std::string jsonEscape(const std::string & value)
{
	std::string result;
	result.reserve(value.size());
	for(const char character : value)
	{
		if(character == '\\' || character == '"')
			result.push_back('\\');
		result.push_back(character);
	}
	return result;
}

void writeAnimationLayout(
	const std::filesystem::path & path,
	const std::wstring & baseName,
	const std::wstring & defFile,
	const std::map<size_t, std::vector<std::wstring>> & frameFiles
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
		output
			<< "\n    {\"group\": " << group
			<< ", \"frames\": []}";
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
			output
				<< "\n    {"
				<< "\"group\": " << group
				<< ", \"frame\": " << frame
				<< ", \"file\": \"" << jsonEscape(HighResMvp::wideToUtf8(baseName + L"/" + frames[frame])) << "\""
				<< ", \"defFile\": \"" << jsonEscape(HighResMvp::wideToUtf8(defFile)) << "\""
				<< ", \"defGroup\": " << group
				<< ", \"defFrame\": " << frame
				<< '}';
		}
	}
	output << "\n  ]\n}\n";
}

std::wstring relativeOutputPath(
	const std::filesystem::path & relativeSource,
	int scale
)
{
	std::filesystem::path relative = relativeSource;
	relative.replace_extension();

	std::wstring generic = relative.generic_wstring();
	const std::wstring lowered = toLower(generic);
	if(lowered.starts_with(L"data/"))
		return L"DATA" + std::to_wstring(scale) + L"X/" + generic.substr(5) + L".PNG";
	if(lowered.starts_with(L"sprites/"))
		return L"SPRITES" + std::to_wstring(scale) + L"X/" + generic.substr(8) + L".PNG";
	return L"DATA" + std::to_wstring(scale) + L"X/GENERIC/" + generic + L".PNG";
}

bool outputComplete(const std::filesystem::path & output, int scale, const std::filesystem::path & input)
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
	return existing.width == source.width * scale
		&& existing.height == source.height * scale;
}

void writeModJson(const std::filesystem::path & outputMod)
{
	std::filesystem::create_directories(outputMod);
	std::ofstream file(outputMod / "mod.json", std::ios::binary | std::ios::trunc);
	if(!file)
		throw std::runtime_error("Failed to write mod.json.");
	file
		<< "{\n"
		<< "  \"modType\": \"Graphical\",\n"
		<< "  \"name\": \"HD Graphics (Real-ESRGAN Core)\",\n"
		<< "  \"description\": \"Static images and DEF animation frames upscaled with Real-ESRGAN X4 and resized to the selected scales.\",\n"
		<< "  \"author\": \"VCMI\",\n"
		<< "  \"version\": \"1.0\",\n"
		<< "  \"contact\": \"https://vcmi.eu\"\n"
		<< "}\n";
}
}

int wmain(int argc, wchar_t ** argv)
{
	try
	{
		CliOptions options = parseArguments(argc, argv);
		if(options.help)
		{
			printUsage();
			return 0;
		}
		if(options.gpu < -1)
			throw std::invalid_argument("--gpu must be zero or greater.");
		if(options.diffBirSteps < 1)
			throw std::invalid_argument("--diffbir-steps must be one or greater.");
		if(options.diffBirDevice != "cuda"
			&& options.diffBirDevice != "cpu"
			&& options.diffBirDevice != "mps")
		{
			throw std::invalid_argument(
				"--diffbir-device must be cuda, cpu, or mps."
			);
		}
		if(options.diffBirPrecision != "fp32"
			&& options.diffBirPrecision != "fp16"
			&& options.diffBirPrecision != "bf16")
		{
			throw std::invalid_argument(
				"--diffbir-precision must be fp32, fp16, or bf16."
			);
		}
		if(!options.controlPipeName.empty())
		{
			if(options.progressJson)
				throw std::invalid_argument(
					"--progress-json cannot be combined with --control-pipe."
				);
			if(!options.inputPaths.empty() || !options.outputModPath.empty()
				|| !options.manifestPath.empty())
			{
				throw std::invalid_argument(
					"--control-pipe cannot be combined with --input, --output-mod, or --manifest."
				);
			}
			HighResMvp::GenerationRunOptions overrides;
			overrides.realEsrganPath = options.realEsrganPath;
			overrides.modelDirectory = options.modelDirectory;
			overrides.diffBirDirectory = options.diffBirDirectory;
			overrides.diffBirPython = options.diffBirPython;
			if(options.modelSpecified)
				overrides.model = options.model;
			if(options.gpuSpecified)
				overrides.gpu = options.gpu;
			if(options.diffBirStepsSpecified)
				overrides.diffBirSteps = options.diffBirSteps;
			if(options.diffBirDeviceSpecified)
				overrides.diffBirDevice = options.diffBirDevice;
			if(options.diffBirPrecisionSpecified)
				overrides.diffBirPrecision = options.diffBirPrecision;
			overrides.force = options.force;
			return HighResMvp::runControlPipeWorker(
				options.controlPipeName,
				overrides
			);
		}
		if(!options.manifestPath.empty())
		{
			if(!options.inputPaths.empty() || !options.outputModPath.empty())
				throw std::invalid_argument(
					"--manifest cannot be combined with --input or --output-mod."
				);
			HighResMvp::ManifestRunOverrides overrides;
			overrides.realEsrganPath = options.realEsrganPath;
			overrides.modelDirectory = options.modelDirectory;
			overrides.diffBirDirectory = options.diffBirDirectory;
			overrides.diffBirPython = options.diffBirPython;
			if(options.modelSpecified)
				overrides.model = options.model;
			if(options.gpuSpecified)
				overrides.gpu = options.gpu;
			if(options.diffBirStepsSpecified)
				overrides.diffBirSteps = options.diffBirSteps;
			if(options.diffBirDeviceSpecified)
				overrides.diffBirDevice = options.diffBirDevice;
			if(options.diffBirPrecisionSpecified)
				overrides.diffBirPrecision = options.diffBirPrecision;
			overrides.force = options.force;
			if(options.progressJson)
			{
				try
				{
					JsonGenerationEventSink events;
					CancellationToken cancellation;
					CancellationHandlerScope cancellationHandler(cancellation);
					HighResMvp::LocalGenerationService service;
					const HighResMvp::GenerationRunSummary result = service.run(
						HighResMvp::loadGenerationJob(options.manifestPath),
						overrides,
						events,
						cancellation
					);
					std::cout << HighResMvp::generationResultToJson(result) << '\n';
					std::cout.flush();
					return result.exitCode;
				}
				catch(const std::exception & exception)
				{
					std::cout << HighResMvp::generationEventToJson(
						HighResMvp::GenerationEvent{
							HighResMvp::GenerationEventKind::ERROR_MESSAGE,
							{},
							{},
							exception.what(),
						}
					) << '\n';
					HighResMvp::GenerationRunSummary failed;
					failed.exitCode = 1;
					std::cout << HighResMvp::generationResultToJson(failed) << '\n';
					std::cout.flush();
					return 1;
				}
			}
			return HighResMvp::runManifest(options.manifestPath, overrides);
		}
		if(options.progressJson)
			throw std::invalid_argument("--progress-json requires --manifest.");
		if(options.inputPaths.empty() || options.outputModPath.empty())
			throw std::invalid_argument("--input and --output-mod are required.");

		for(std::filesystem::path & input : options.inputPaths)
			input = std::filesystem::absolute(input);
		options.outputModPath = std::filesystem::absolute(options.outputModPath);
		const InputSet inputs = collectInputs(options.inputPaths);
		if(inputs.images.empty() && inputs.defs.empty())
			throw std::invalid_argument("No supported image or DEF files were found.");

		if(options.realEsrganPath.empty())
		{
			options.realEsrganPath = HighResMvp::executableDirectory()
				/ L"realesrgan"
				/ L"realesrgan-ncnn-vulkan.exe";
		}
		else
		{
			options.realEsrganPath = std::filesystem::absolute(options.realEsrganPath);
		}
		if(!std::filesystem::is_regular_file(options.realEsrganPath))
			throw std::invalid_argument("Real-ESRGAN executable does not exist.");

		if(options.modelDirectory.empty())
			options.modelDirectory = options.realEsrganPath.parent_path() / L"models";
		else
			options.modelDirectory = std::filesystem::absolute(options.modelDirectory);
		if(!std::filesystem::is_regular_file(options.modelDirectory / (options.model + L".param"))
			|| !std::filesystem::is_regular_file(options.modelDirectory / (options.model + L".bin")))
		{
			throw std::invalid_argument("Real-ESRGAN X4 model files are missing.");
		}

		const std::filesystem::path cacheDirectory =
			options.outputModPath / L".cache" / options.model;
		const std::filesystem::path workDirectory =
			options.outputModPath / L".work";
		std::filesystem::create_directories(cacheDirectory);
		std::filesystem::create_directories(workDirectory);

		auto currentConfig = std::make_shared<HighResMvp::MvpConfig>();
		currentConfig->realEsrganExecutable = options.realEsrganPath;
		currentConfig->modelDirectory = options.modelDirectory;
		currentConfig->cacheDirectory = cacheDirectory;
		currentConfig->workDirectory = workDirectory;
		currentConfig->model = options.model;
		currentConfig->gpu = options.gpu;

		PipelineRegistry registry;
		registry.registerDecode(
			"decode.input",
			[currentConfig]()
			{
				return std::make_shared<HighResMvp::InputDecodeStage>(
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
			[currentConfig]() { return std::make_shared<HighResMvp::RealEsrganStage>(*currentConfig); }
		);
		registry.registerTransform(
			PipelineSlot::Reconstruct,
			"reconstruct.identity",
			[]() { return std::make_shared<IdentityTransformStage>("Reconstruct"); }
		);
		registry.registerTransform(
			PipelineSlot::Postprocess,
			"postprocess.identity",
			[]() { return std::make_shared<IdentityTransformStage>("Postprocess"); }
		);
		registry.registerDownscale(
			"downscale.area",
			[currentConfig]() { return std::make_shared<HighResMvp::FinalizeScaleStage>(*currentConfig); }
		);
		registry.registerEncode(
			"encode.png",
			[currentConfig]() { return std::make_shared<HighResMvp::PngEncodeStage>(*currentConfig); }
		);
		registry.registerCommit(
			"commit.file",
			[currentConfig]() { return std::make_shared<HighResMvp::FileCommitStage>(*currentConfig); }
		);

		const PipelinePlan plan{
			.name = "realesrgan-core",
			.decode = "decode.input",
			.prepare = "prepare.identity",
			.upscale = "upscale.realesrgan",
			.reconstruct = "reconstruct.identity",
			.postprocess = "postprocess.identity",
			.downscale = "downscale.area",
			.encode = "encode.png",
			.commit = "commit.file",
		};

		CancellationToken cancellation;
		ConsoleProgressSink progress;
		StageContext context{cancellation, progress};
		CancellationHandlerScope cancellationHandler(cancellation);

		size_t generated = 0;
		size_t skipped = 0;
		size_t failed = 0;
		size_t jobIndex = 0;

		const auto runAsset = [
			&currentConfig,
			&registry,
			&plan,
			&context,
			&workDirectory,
			&jobIndex,
			&generated,
			&failed
		](
			const std::filesystem::path & source,
			const std::filesystem::path & output,
			int scale,
			int quantizationBits,
			const std::string & requestId
		)
		{
			currentConfig->inputPath = source;
			currentConfig->outputPath = output;
			currentConfig->temporaryImagePath =
				workDirectory / (L"job-" + std::to_wstring(jobIndex++) + L".x4.png");
			currentConfig->scale = scale;
			currentConfig->quantizationBits = quantizationBits;

			Result<PipelineRecipe> built = registry.build(plan);
			if(!built)
			{
				std::cerr << "Pipeline error [" << built.error().stage << "]: "
					<< built.error().message << '\n';
				++failed;
				return false;
			}
			PipelineRecipe recipe = std::move(built).value();
			AssetRequest request;
			request.id = requestId;
			request.targetScale = scale;

			PipelineRunner runner;
			const RunReport report = runner.run(recipe, {request}, context);
			if(report.failures.empty() && report.committed.size() == 1)
			{
				++generated;
				return true;
			}

			++failed;
			for(const StageError & failure : report.failures)
			{
				std::cerr
					<< HighResMvp::wideToUtf8(source.wstring())
					<< " x" << scale
					<< " [" << failure.stage << "] "
					<< failure.message << '\n';
			}
			return false;
		};

		for(const InputAsset & asset : inputs.images)
		{
			const std::filesystem::path & source = asset.source;
			for(const int scale : options.scales)
			{
				if(cancellation.isCancelled())
					break;

				const std::filesystem::path output =
					options.outputModPath
					/ L"content"
					/ relativeOutputPath(asset.relative, scale);
				if(!options.force && outputComplete(output, scale, source))
				{
					++skipped;
					std::cout << "Skipped: " << HighResMvp::wideToUtf8(output.wstring()) << '\n';
					continue;
				}

				runAsset(
					source,
					output,
					scale,
					0,
					HighResMvp::wideToUtf8(source.filename().wstring())
						+ " x" + std::to_string(scale)
				);
			}
			if(cancellation.isCancelled())
				break;
		}

		for(const InputAsset & asset : inputs.defs)
		{
			if(cancellation.isCancelled())
				break;
			const std::filesystem::path & source = asset.source;

			HighResMvp::DefAnimation animation;
			std::string error;
			if(!HighResMvp::decodeDefFile(source, animation, error))
			{
				++failed;
				std::cerr << HighResMvp::wideToUtf8(source.wstring())
					<< ": " << error << '\n';
				continue;
			}

			std::wstring genericDef = asset.relative.generic_wstring();
			if(toLower(genericDef).starts_with(L"sprites/"))
				genericDef = genericDef.substr(8);
			const std::wstring baseName = source.stem().wstring();

			for(const int scale : options.scales)
			{
				if(cancellation.isCancelled())
					break;

				const std::filesystem::path scaleRoot =
					options.outputModPath
					/ L"content"
					/ (L"SPRITES" + std::to_wstring(scale) + L"X");
				const std::filesystem::path frameRoot = scaleRoot / baseName;
				const std::filesystem::path layoutPath =
					scaleRoot / (baseName + L".JSON");
				std::map<size_t, std::vector<std::wstring>> frameFiles;
				bool animationFailed = false;

				for(const auto & [group, frames] : animation.groups)
				{
					for(size_t frameIndex = 0; frameIndex < frames.size(); ++frameIndex)
					{
						const HighResMvp::DefFrame & frame = frames[frameIndex];
						const std::wstring frameName =
							animationFrameName(group, frameIndex);
						const std::filesystem::path temporaryFrame =
							workDirectory
							/ (L"job-" + std::to_wstring(jobIndex++)
								+ L"-def-frame.png");
						if(!HighResMvp::writePngFile(
							temporaryFrame,
							frame.pixels,
							frame.width,
							frame.height,
							5,
							error))
						{
							++failed;
							animationFailed = true;
							break;
						}

						const std::filesystem::path output = frameRoot / frameName;
						if(!options.force && outputComplete(output, scale, temporaryFrame))
						{
							++skipped;
						}
						else if(!runAsset(
							temporaryFrame,
							output,
							scale,
							5,
							HighResMvp::wideToUtf8(baseName)
								+ " group " + std::to_string(group)
								+ " frame " + std::to_string(frameIndex)
								+ " x" + std::to_string(scale)))
						{
							animationFailed = true;
							break;
						}
						frameFiles[group].push_back(frameName);
					}
					if(animationFailed)
						break;
				}

				if(!animationFailed)
				{
					writeAnimationLayout(
						layoutPath,
						baseName,
						genericDef,
						frameFiles
					);
				}
			}
		}

		if(cancellation.isCancelled())
		{
			std::cerr << "Canceled.\n";
			return 130;
		}

		std::error_code cleanupError;
		std::filesystem::remove_all(workDirectory, cleanupError);
		writeModJson(options.outputModPath);
		std::cout
			<< "Generated: " << generated
			<< ", skipped: " << skipped
			<< ", failed: " << failed << '\n'
			<< "Mod: " << HighResMvp::wideToUtf8(options.outputModPath.wstring()) << '\n';
		return failed == 0 ? 0 : 1;
	}
	catch(const std::exception & exception)
	{
		std::cerr << "Error: " << exception.what() << '\n';
		return 1;
	}
	catch(...)
	{
		std::cerr << "Error: unknown failure.\n";
		return 1;
	}
}
