/*
 * main.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "MvpStages.h"
#include "RealEsrganProcess.h"

#include "highresgen/pipeline/PipelineRegistry.h"

#include <windows.h>

#include <atomic>
#include <cwctype>
#include <exception>
#include <filesystem>
#include <iostream>
#include <memory>
#include <mutex>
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

	CancellationHandlerScope(const CancellationHandlerScope &) = delete;
	CancellationHandlerScope & operator=(const CancellationHandlerScope &) = delete;
};

class TemporaryFileCleanup
{
public:
	explicit TemporaryFileCleanup(std::filesystem::path path)
		: path(std::move(path))
	{}

	~TemporaryFileCleanup()
	{
		std::error_code errorCode;
		std::filesystem::remove(path, errorCode);
	}

	TemporaryFileCleanup(const TemporaryFileCleanup &) = delete;
	TemporaryFileCleanup & operator=(const TemporaryFileCleanup &) = delete;

private:
	std::filesystem::path path;
};

struct CliOptions
{
	std::filesystem::path inputPath;
	std::filesystem::path outputPath;
	std::filesystem::path realEsrganPath;
	std::filesystem::path modelDirectory;
	std::wstring model;
	int scale = 4;
	int gpu = -1;
	bool help = false;
};

void printUsage()
{
	std::cout
		<< "Usage:\n"
		<< "  highres_realesrgan_mvp --input <image> --output <output.png> [options]\n\n"
		<< "Options:\n"
		<< "  --scale <2|3|4>         Output scale. Default: 4.\n"
		<< "  --model <name>          Real-ESRGAN model name.\n"
		<< "  --model-dir <path>      Directory containing Real-ESRGAN models.\n"
		<< "  --gpu <index>           Vulkan GPU index.\n"
		<< "  --realesrgan <path>     Path to realesrgan-ncnn-vulkan.exe.\n"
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

std::wstring toLower(std::wstring value)
{
	for(wchar_t & character : value)
		character = static_cast<wchar_t>(std::towlower(character));
	return value;
}

CliOptions parseArguments(int argumentCount, wchar_t ** arguments)
{
	CliOptions options;
	for(int index = 1; index < argumentCount; ++index)
	{
		const std::wstring argument = arguments[index];
		const auto requireValue = [&]() -> std::wstring
		{
			if(index + 1 >= argumentCount)
				throw std::invalid_argument(
					"Missing value for " + HighResMvp::wideToUtf8(argument) + "."
				);
			return arguments[++index];
		};

		if(argument == L"--help" || argument == L"-h")
			options.help = true;
		else if(argument == L"--input" || argument == L"-i")
			options.inputPath = requireValue();
		else if(argument == L"--output" || argument == L"-o")
			options.outputPath = requireValue();
		else if(argument == L"--scale" || argument == L"-s")
			options.scale = parseInteger(requireValue(), "--scale");
		else if(argument == L"--model")
			options.model = requireValue();
		else if(argument == L"--model-dir")
			options.modelDirectory = requireValue();
		else if(argument == L"--gpu" || argument == L"-g")
			options.gpu = parseInteger(requireValue(), "--gpu");
		else if(argument == L"--realesrgan")
			options.realEsrganPath = requireValue();
		else
			throw std::invalid_argument(
				"Unknown argument: " + HighResMvp::wideToUtf8(argument) + "."
			);
	}
	return options;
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

		if(options.inputPath.empty() || options.outputPath.empty())
			throw std::invalid_argument("--input and --output are required.");
		if(options.scale < 2 || options.scale > 4)
			throw std::invalid_argument("--scale must be 2, 3, or 4.");
		if(options.gpu < -1)
			throw std::invalid_argument("--gpu must be zero or greater.");

		options.inputPath = std::filesystem::absolute(options.inputPath);
		options.outputPath = std::filesystem::absolute(options.outputPath);
		if(!std::filesystem::is_regular_file(options.inputPath))
			throw std::invalid_argument("Input image does not exist.");
		if(options.inputPath == options.outputPath)
			throw std::invalid_argument("Input and output paths must be different.");
		if(toLower(options.outputPath.extension().wstring()) != L".png")
			throw std::invalid_argument("The output path must use the .png extension.");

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

		if(options.model.empty())
			options.model = L"realesrgan-x4plus";

		const bool hasBaseModel =
			std::filesystem::is_regular_file(options.modelDirectory / (options.model + L".param"))
			&& std::filesystem::is_regular_file(options.modelDirectory / (options.model + L".bin"));
		if(!hasBaseModel)
		{
			throw std::invalid_argument("Real-ESRGAN model files are missing.");
		}

		std::error_code errorCode;
		std::filesystem::create_directories(options.outputPath.parent_path(), errorCode);
		if(errorCode)
			throw std::runtime_error("Failed to create the output directory.");

		HighResMvp::MvpConfig config;
		config.inputPath = options.inputPath;
		config.outputPath = options.outputPath;
		config.temporaryImagePath =
			options.outputPath.parent_path()
			/ (options.outputPath.stem().wstring() + L".realesrgan.tmp.png");
		config.realEsrganExecutable = options.realEsrganPath;
		config.modelDirectory = options.modelDirectory;
		config.cacheDirectory =
			options.outputPath.parent_path() / L".realesrgan-cache" / L"realesrgan-x4plus";
		config.workDirectory = options.outputPath.parent_path() / L".realesrgan-work";
		config.model = options.model;
		config.scale = options.scale;
		config.gpu = options.gpu;

		PipelineRegistry registry;
		registry.registerDecode(
			"decode.input",
			[config]()
			{
				return std::make_shared<HighResMvp::InputDecodeStage>(
					config.inputPath,
					config.quantizationBits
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
			[config]() { return std::make_shared<HighResMvp::RealEsrganStage>(config); }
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
			"downscale.finalize",
			[config]() { return std::make_shared<HighResMvp::FinalizeScaleStage>(config); }
		);
		registry.registerEncode(
			"encode.png",
			[config]() { return std::make_shared<HighResMvp::PngEncodeStage>(config); }
		);
		registry.registerCommit(
			"commit.file",
			[config]() { return std::make_shared<HighResMvp::FileCommitStage>(config); }
		);

		const PipelinePlan plan{
			.name = "realesrgan-mvp",
			.decode = "decode.input",
			.prepare = "prepare.identity",
			.upscale = "upscale.realesrgan",
			.reconstruct = "reconstruct.identity",
			.postprocess = "postprocess.identity",
			.downscale = "downscale.finalize",
			.encode = "encode.png",
			.commit = "commit.file",
		};

		Result<PipelineRecipe> builtRecipe = registry.build(plan);
		if(!builtRecipe)
			throw std::runtime_error(builtRecipe.error().message);
		PipelineRecipe recipe = std::move(builtRecipe).value();

		CancellationToken cancellation;
		ConsoleProgressSink progress;
		StageContext context{cancellation, progress};
		CancellationHandlerScope cancellationHandler(cancellation);
		TemporaryFileCleanup temporaryFileCleanup(config.temporaryImagePath);

		std::cout
			<< "Input: " << HighResMvp::wideToUtf8(options.inputPath.wstring()) << '\n'
			<< "Output: " << HighResMvp::wideToUtf8(options.outputPath.wstring()) << '\n'
			<< "Model: " << HighResMvp::wideToUtf8(options.model)
			<< ", scale: x" << options.scale << '\n';

		AssetRequest request;
		request.id = HighResMvp::wideToUtf8(options.inputPath.filename().wstring());
		request.kind = AssetKind::IMAGE;
		request.targetScale = options.scale;

		PipelineRunner runner;
		const RunReport report = runner.run(recipe, {request}, context);
		std::filesystem::remove_all(config.workDirectory, errorCode);

		if(!report.failures.empty())
		{
			bool cancelled = false;
			for(const StageError & failure : report.failures)
			{
				std::cerr
					<< '[' << failure.stage << "] "
					<< failure.message << '\n';
				cancelled = cancelled || failure.kind == ErrorKind::CANCELLED;
			}
			return cancelled ? 130 : 1;
		}

		if(report.committed.size() != 1)
			throw std::runtime_error("Pipeline completed without exactly one committed output.");

		std::cout << "Committed: " << report.committed.front().paths.front() << '\n';
		return 0;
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
