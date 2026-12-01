/*
 * CoreGeneratorTest.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "ImageCodec.h"
#include "ControlProtocol.h"
#include "DefCodec.h"
#include "GenerationWorkerClient.h"
#include "LodArchive.h"
#include "Manifest.h"
#include "ManifestCodec.h"
#include "ManifestRunner.h"
#include "PathUtils.h"
#include "WorkerProtocol.h"
#include "ZipWriter.h"

#include <algorithm>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
class TestFailure final : public std::runtime_error
{
public:
	using std::runtime_error::runtime_error;
};

void check(bool condition, const char * expression, int line)
{
	if(!condition)
		throw TestFailure(std::to_string(line) + ": check failed: " + expression);
}

#define CHECK(expression) check(static_cast<bool>(expression), #expression, __LINE__)

void writeBytes(const std::filesystem::path & path, const std::vector<unsigned char> & bytes)
{
	std::ofstream output(path, std::ios::binary | std::ios::trunc);
	output.write(
		reinterpret_cast<const char *>(bytes.data()),
		static_cast<std::streamsize>(bytes.size())
	);
}

std::vector<unsigned char> makePcx()
{
	std::vector<unsigned char> bytes(24);
	const uint32_t fileSize = 12;
	const uint32_t width = 2;
	const uint32_t height = 2;
	for(size_t index = 0; index < 4; ++index)
	{
		bytes[index] = static_cast<unsigned char>(fileSize >> (index * 8));
		bytes[4 + index] = static_cast<unsigned char>(width >> (index * 8));
		bytes[8 + index] = static_cast<unsigned char>(height >> (index * 8));
	}

	const unsigned char colors[12] = {
		0, 0, 255,
		0, 255, 0,
		255, 0, 0,
		0, 255, 255,
	};
	for(size_t index = 0; index < sizeof(colors); ++index)
		bytes[12 + index] = colors[index];
	return bytes;
}

std::vector<unsigned char> makeDef()
{
	const size_t groupOffset = 16 + 256 * 3;
	const size_t frameOffset = groupOffset + 16 + 13 + 4;
	std::vector<unsigned char> bytes(frameOffset + 36);
	bytes[12] = 1;

	const unsigned char palette[4][3] = {
		{0, 0, 0},
		{255, 0, 0},
		{0, 255, 0},
		{0, 0, 255},
	};
	for(size_t index = 0; index < 4; ++index)
	{
		bytes[16 + index * 3 + 0] = palette[index][0];
		bytes[16 + index * 3 + 1] = palette[index][1];
		bytes[16 + index * 3 + 2] = palette[index][2];
	}

	const auto write32 = [&bytes](size_t offset, uint32_t value)
	{
		for(size_t index = 0; index < 4; ++index)
			bytes[offset + index] = static_cast<unsigned char>(value >> (index * 8));
	};
	write32(groupOffset, 0);
	write32(groupOffset + 4, 1);
	write32(groupOffset + 16 + 13, static_cast<uint32_t>(frameOffset));
	write32(frameOffset + 8, 2);
	write32(frameOffset + 12, 2);
	write32(frameOffset + 16, 2);
	write32(frameOffset + 20, 2);
	bytes[frameOffset + 32] = 0;
	bytes[frameOffset + 33] = 1;
	bytes[frameOffset + 34] = 2;
	bytes[frameOffset + 35] = 3;
	return bytes;
}

std::vector<unsigned char> makeLod(const std::string & name, const std::vector<unsigned char> & payload)
{
	const size_t tableOffset = 0x5c;
	const size_t dataOffset = tableOffset + 32;
	std::vector<unsigned char> bytes(dataOffset + payload.size());
	const auto write32 = [&bytes](size_t offset, uint32_t value)
	{
		for(size_t index = 0; index < 4; ++index)
			bytes[offset + index] = static_cast<unsigned char>(value >> (index * 8));
	};
	write32(8, 1);
	std::copy(name.begin(), name.end(), bytes.begin() + tableOffset);
	write32(tableOffset + 16, static_cast<uint32_t>(dataOffset));
	write32(tableOffset + 20, static_cast<uint32_t>(payload.size()));
	write32(tableOffset + 28, 0);
	std::copy(payload.begin(), payload.end(), bytes.begin() + dataOffset);
	return bytes;
}

void expectInvalidManifest(const std::string & json, const std::filesystem::path & path)
{
	bool failed = false;
	try
	{
		(void)HighResMvp::parseManifest(json, path);
	}
	catch(const std::invalid_argument &)
	{
		failed = true;
	}
	CHECK(failed);
}

void testPcxDecode(const std::filesystem::path & directory)
{
	const std::filesystem::path path = directory / "test.pcx";
	writeBytes(path, makePcx());

	HighResMvp::DecodedImage image;
	std::string error;
	CHECK(HighResMvp::decodeImage(path, image, error));
	CHECK(image.width == 2);
	CHECK(image.height == 2);
	CHECK(image.quantizationBits == 7);
	CHECK(image.pixels.size() == 16);
	CHECK(image.pixels[0] == 255);
	CHECK(image.pixels[1] == 0);
	CHECK(image.pixels[2] == 0);
}

void testAreaResize()
{
	HighResMvp::DecodedImage source;
	source.width = 4;
	source.height = 4;
	source.quantizationBits = 8;
	source.pixels.assign(4 * 4 * 4, 80);
	for(size_t index = 3; index < source.pixels.size(); index += 4)
		source.pixels[index] = 255;
	for(size_t pixel = 0; pixel < 8; ++pixel)
	{
		source.pixels[pixel * 4 + 0] = 0;
		source.pixels[pixel * 4 + 1] = 0;
		source.pixels[pixel * 4 + 2] = 0;
	}

	HighResMvp::DecodedImage target;
	std::string error;
	CHECK(HighResMvp::resizeArea(source, 2, 2, target, error));
	CHECK(target.width == 2);
	CHECK(target.height == 2);
	CHECK(target.pixels.size() == 16);
	CHECK(target.pixels[0] == 0);
	CHECK(target.pixels[8] == 80);
}

void testPngRoundTrip(const std::filesystem::path & directory)
{
	std::vector<unsigned char> pixels{
		255, 0, 0, 255,
		0, 255, 0, 255,
		0, 0, 255, 255,
		255, 255, 0, 255,
	};
	const std::filesystem::path path = directory / "roundtrip.png";
	std::string error;
	CHECK(HighResMvp::writePngFile(path, pixels, 2, 2, 5, error));

	HighResMvp::DecodedImage decoded;
	CHECK(HighResMvp::decodeImage(path, decoded, error));
	CHECK(decoded.width == 2);
	CHECK(decoded.height == 2);
	CHECK(decoded.pixels.size() == pixels.size());
}

void testHashing()
{
	HighResMvp::DecodedImage first;
	first.width = 2;
	first.height = 2;
	first.pixels.assign(16, 10);
	HighResMvp::DecodedImage second = first;
	CHECK(HighResMvp::hashImage(first) == HighResMvp::hashImage(second));
	second.pixels[0] = 20;
	CHECK(HighResMvp::hashImage(first) != HighResMvp::hashImage(second));
}

void testDefDecode(const std::filesystem::path & directory)
{
	const std::filesystem::path path = directory / "test.def";
	writeBytes(path, makeDef());

	HighResMvp::DefAnimation animation;
	std::string error;
	CHECK(HighResMvp::decodeDefFile(path, animation, error));
	CHECK(animation.groups.size() == 1);
	const auto group = animation.groups.find(0);
	CHECK(group != animation.groups.end());
	CHECK(group->second.size() == 1);
	CHECK(group->second.front().width == 2);
	CHECK(group->second.front().height == 2);
	CHECK(group->second.front().pixels[3] == 0);
	CHECK(group->second.front().pixels[15] == 255);
}

void testLodEntry(const std::filesystem::path & directory)
{
	const std::filesystem::path path = directory / "test.lod";
	const std::vector<unsigned char> payload{1, 2, 3, 4, 5};
	writeBytes(path, makeLod("ARCHER.PCX", payload));

	std::vector<unsigned char> extracted;
	std::string error;
	CHECK(HighResMvp::readLodEntry(
		path,
		"DATA/CREATURES/ARCHER.PCX",
		extracted,
		error
	));
	CHECK(extracted == payload);
	CHECK(!HighResMvp::readLodEntry(path, "MISSING.PCX", extracted, error));
}

void testManifestParsing(const std::filesystem::path & directory)
{
	const std::string json = R"({
		"manifestVersion": 1,
		"requiredCapabilities": ["realesrgan", "png"],
		"categories": [
			{
				"id": "castle",
				"algorithm": "realesrgan",
				"pack": {
					"path": "town/castle.zip",
					"format": "zip"
				},
				"outputDirectory": "castle",
				"files": [
					{
						"id": "archer",
						"source": {
							"path": "input/ARCHER.PCX"
						},
						"type": "image"
					}
				]
			}
		],
		"mappings": [
			{
				"action": "replaceResource",
				"source": {
					"category": "castle",
					"file": "archer"
				},
				"target": {
					"resourceId": "DATA/CREATURES/ARCHER.PCX",
					"kind": "image"
				}
			}
		],
		"output": {
			"directory": "generated"
		},
		"generation": {
			"scales": [4],
			"pipeline": {
				"upscale": "realesrgan",
				"reconstruct": "none",
				"downscale": "area"
			}
		}
	})";
	const std::filesystem::path manifestPath = directory / "manifest.json";
	const HighResMvp::Manifest manifest =
		HighResMvp::parseManifest(json, manifestPath);
	CHECK(manifest.categories.size() == 1);
	CHECK(manifest.categories.front().algorithm == HighResMvp::CategoryAlgorithm::REALESRGAN);
	CHECK(manifest.categories.front().pack.has_value());
	CHECK(manifest.categories.front().pack->deterministic);
	CHECK(manifest.output.contentDirectory == "content");
	CHECK(manifest.output.format == HighResMvp::OutputFormat::PNG);
	CHECK(
		HighResMvp::resolveManifestPath(manifest, "input/ARCHER.PCX")
		== directory / "input/ARCHER.PCX"
	);
	const std::string encoded = HighResMvp::encodeGenerationJob(manifest);
	const HighResMvp::GenerationJob decoded =
		HighResMvp::decodeGenerationJob(encoded, manifestPath);
	CHECK(decoded.categories.size() == 1);
	CHECK(decoded.categories.front().algorithm == HighResMvp::CategoryAlgorithm::REALESRGAN);
	CHECK(decoded.categories.front().files.front().id == "archer");
	CHECK(decoded.categories.front().files.front().source.path == "input/ARCHER.PCX");
	CHECK(!decoded.categories.front().files.front().source.entry);
	CHECK(decoded.generation.scales == std::vector<int>{4});
	CHECK(decoded.output.format == HighResMvp::OutputFormat::PNG);

	const std::string diffBirJson = R"({
		"manifestVersion": 1,
		"requiredCapabilities": ["realesrgan", "diffbir", "png"],
		"categories": [
			{
				"id": "realesrgan-files",
				"algorithm": "realesrgan",
				"files": [{"id": "image", "source": {"path": "in/image.png"}}]
			},
			{
				"id": "diffbir-files",
				"algorithm": "diffbir-10-step",
				"files": [{"id": "portrait", "source": {"path": "in/portrait.png"}}]
			}
		],
		"output": {"directory": "out"},
		"generation": {
			"scales": [2],
			"pipeline": {
				"upscale": "realesrgan",
				"reconstruct": "none",
				"downscale": "area"
			},
			"diffbir": {
				"directory": "tools/diffbir",
				"python": "tools/diffbir-env/python.exe",
				"steps": 10,
				"device": "cuda",
				"precision": "fp16",
				"cfgScale": 4.5
			}
		}
	})";
	const HighResMvp::GenerationJob diffBir =
		HighResMvp::parseManifest(diffBirJson, manifestPath);
	CHECK(diffBir.categories.size() == 2);
	CHECK(
		diffBir.categories.at(0).algorithm
		== HighResMvp::CategoryAlgorithm::REALESRGAN
	);
	CHECK(
		diffBir.categories.at(1).algorithm
		== HighResMvp::CategoryAlgorithm::DIFFBIR
	);
	CHECK(diffBir.generation.diffbir.steps == 10);
	CHECK(diffBir.generation.diffbir.device == "cuda");
	CHECK(diffBir.generation.diffbir.precision == "fp16");
	CHECK(diffBir.generation.diffbir.cfgScale == 4.5);
	const HighResMvp::GenerationJob diffBirRoundTrip =
		HighResMvp::decodeGenerationJob(
			HighResMvp::encodeGenerationJob(diffBir),
			manifestPath
		);
	CHECK(diffBirRoundTrip.categories.size() == diffBir.categories.size());
	CHECK(
		diffBirRoundTrip.categories.at(1).algorithm
		== HighResMvp::CategoryAlgorithm::DIFFBIR
	);
	CHECK(diffBirRoundTrip.generation.diffbir.directory == "tools/diffbir");
	CHECK(diffBirRoundTrip.generation.diffbir.python == "tools/diffbir-env/python.exe");
	CHECK(diffBirRoundTrip.generation.diffbir.steps == 10);
	CHECK(diffBirRoundTrip.generation.diffbir.cfgScale == 4.5);

	const HighResMvp::GenerationJob legacy = HighResMvp::parseManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "legacy",
				"files": [{"id": "legacy-file", "path": "legacy.png"}]
			}],
			"output": {"directory": "out"},
			"generation": {"scales": [4]}
		})",
		manifestPath
	);
	CHECK(legacy.categories.front().files.front().source.path == "legacy.png");

	const HighResMvp::GenerationJob sourceWithEntry = HighResMvp::parseManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "lod",
				"files": [{
					"id": "archer",
					"source": {
						"path": "DATA/H3ab_1.lod",
						"entry": "DATA/CREATURES/ARCHER.PCX"
					}
				}]
			}],
			"output": {"directory": "out"},
			"generation": {"scales": [4]}
		})",
		manifestPath
	);
	CHECK(sourceWithEntry.categories.front().files.front().source.path == "DATA/H3ab_1.lod");
	CHECK(
		sourceWithEntry.categories.front().files.front().source.entry
		== "DATA/CREATURES/ARCHER.PCX"
	);

	expectInvalidManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "g",
				"files": [{"id": "f", "path": "a.png", "unknown": true}]
			}],
			"output": {"directory": "out"},
			"generation": {"scales": [4]}
		})",
		manifestPath
	);
	expectInvalidManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "g",
				"files": [{
					"id": "f",
					"path": "a.png",
					"algorithm": "realesrgan"
				}]
			}],
			"output": {"directory": "out"},
			"generation": {"scales": [4]}
		})",
		manifestPath
	);
	expectInvalidManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "g",
				"files": [
					{"id": "f", "path": "a.png"},
					{"id": "f", "path": "b.png"}
				]
			}],
			"output": {"directory": "out"},
			"generation": {"scales": [4]}
		})",
		manifestPath
	);
	expectInvalidManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "g",
				"files": [{"id": "f", "path": "a.png"}]
			}],
			"mappings": [{
				"action": "replaceResource",
				"source": {"category": "missing", "file": "f"},
				"target": {"resourceId": "DATA/A.PCX"}
			}],
			"output": {"directory": "out"},
			"generation": {"scales": [4]}
		})",
		manifestPath
	);
	expectInvalidManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "g",
				"files": [{
					"id": "f",
					"source": {"path": "a.png"},
					"path": "b.png"
				}]
			}],
			"output": {"directory": "out"},
			"generation": {"scales": [4]}
		})",
		manifestPath
	);
	expectInvalidManifest(
		R"({
			"manifestVersion": 1,
			"requiredCapabilities": ["unknown-capability"],
			"categories": [{
				"id": "g",
				"files": [{"id": "f", "path": "a.png"}]
			}],
			"output": {"directory": "out"},
			"generation": {"scales": [4]}
		})",
		manifestPath
	);
	expectInvalidManifest(
		R"({
			"manifestVersion": 1,
			"categories": [{
				"id": "diffbir",
				"algorithm": "diffbir-10-step",
				"files": [{"id": "f", "path": "a.png"}]
			}],
			"output": {"directory": "out"},
			"generation": {
				"scales": [2],
				"diffbir": {"device": "not-a-device"}
			}
		})",
		manifestPath
	);
}

class TestGenerationEvents final : public HighResMvp::GenerationEventSink
{
public:
	void report(const HighResMvp::GenerationEvent & event) override
	{
		events.push_back(event);
	}

	std::vector<HighResMvp::GenerationEvent> events;
};

void testTypedGenerationService(const std::filesystem::path & directory)
{
	HighResMvp::GenerationJob job;
	job.baseDirectory = directory;
	job.manifestVersion = 1;
	job.output.directory = "typed-output";
	job.generation.scales = {4};
	job.generation.pipeline.upscale = HighResMvp::UpscaleMethod::NONE;

	HighResMvp::ManifestCategory category;
	category.id = "category";
	HighResMvp::ManifestInput input;
	input.id = "file";
	input.source.path = "missing.png";
	input.type = HighResMvp::ManifestInputType::IMAGE;
	category.files.push_back(input);
	job.categories.push_back(category);

	TestGenerationEvents events;
	HighResPipeline::CancellationToken cancellation;
	HighResMvp::LocalGenerationService service;
	const HighResMvp::GenerationRunSummary result =
		service.run(job, {}, events, cancellation);
	CHECK(result.exitCode != 0);
	CHECK(!events.events.empty());
	CHECK(events.events.back().kind == HighResMvp::GenerationEventKind::ERROR_MESSAGE);
}

void testWorkerProtocol()
{
	const std::string hello = HighResMvp::generationHelloToJson();
	CHECK(hello.find("\"type\":\"hello\"") != std::string::npos);
	CHECK(hello.find("\"protocolVersion\":1") != std::string::npos);
	CHECK(hello.find("\"manifest\"") != std::string::npos);
	CHECK(hello.find("\"diffbir\"") != std::string::npos);
	CHECK(hello.find("\"progressEta\"") != std::string::npos);

	const std::string helloAck = HighResMvp::generationHelloAckToJson();
	CHECK(helloAck.find("\"type\":\"helloAck\"") != std::string::npos);
	CHECK(helloAck.find("\"protocolVersion\":1") != std::string::npos);

	const std::string progress = HighResMvp::generationEventToJson(
		HighResMvp::GenerationEvent{
			HighResMvp::GenerationEventKind::PROGRESS,
			"Upscale",
			"asset",
			{},
			1,
			2,
			4,
			1234,
		}
	);
	CHECK(progress.find("\"type\":\"progress\"") != std::string::npos);
	CHECK(progress.find("\"completed\":1") != std::string::npos);
	CHECK(progress.find("\"scale\":4") != std::string::npos);
	CHECK(progress.find("\"remainingMs\":1234") != std::string::npos);

	const std::string resource = HighResMvp::generationEventToJson(
		HighResMvp::GenerationEvent{
			HighResMvp::GenerationEventKind::RESOURCE_GENERATED,
			"Commit",
			"asset",
			{},
			1,
			1,
			4,
			std::nullopt,
			"content/DATA4X/ASSET.PNG",
		}
	);
	CHECK(resource.find("\"type\":\"resource\"") != std::string::npos);
	CHECK(resource.find("\"output\":\"content/DATA4X/ASSET.PNG\"") != std::string::npos);

	const std::string skipped = HighResMvp::generationEventToJson(
		HighResMvp::GenerationEvent{
			HighResMvp::GenerationEventKind::SKIPPED,
			"Resume",
			"asset",
			"outputComplete",
			0,
			0,
			4,
			std::nullopt,
			"content/DATA4X/ASSET.PNG",
		}
	);
	CHECK(skipped.find("\"type\":\"skipped\"") != std::string::npos);
	CHECK(skipped.find("\"message\":\"outputComplete\"") != std::string::npos);

	HighResMvp::GenerationRunSummary result;
	result.exitCode = 0;
	result.generated = 2;
	const std::string finished = HighResMvp::generationResultToJson(result);
	CHECK(finished.find("\"type\":\"finished\"") != std::string::npos);
	CHECK(finished.find("\"generated\":2") != std::string::npos);
}

void testControlFrame()
{
	const std::vector<unsigned char> frame =
		HighResMvp::encodeControlFrame("{\"type\":\"cancel\"}");
	std::string buffer(frame.begin(), frame.end());
	std::string message;
	std::string error;
	CHECK(
		HighResMvp::extractControlFrame(buffer, message, error)
		== HighResMvp::FrameExtractStatus::MESSAGE
	);
	CHECK(message == "{\"type\":\"cancel\"}");
	CHECK(buffer.empty());

	buffer.assign(frame.begin(), frame.begin() + 2);
	CHECK(
		HighResMvp::extractControlFrame(buffer, message, error)
		== HighResMvp::FrameExtractStatus::INCOMPLETE
	);
	buffer.append(frame.begin() + 2, frame.end());
	CHECK(
		HighResMvp::extractControlFrame(buffer, message, error)
		== HighResMvp::FrameExtractStatus::MESSAGE
	);
}

void testWorkerProcessClient(
	const std::filesystem::path & directory,
	const std::filesystem::path & workerExecutable
)
{
	HighResMvp::GenerationJob job;
	job.baseDirectory = directory;
	job.output.directory = "process-worker-output";
	job.generation.scales = {4};
	job.generation.pipeline.upscale = HighResMvp::UpscaleMethod::NONE;
	job.requiredCapabilities = {"realesrgan"};

	HighResMvp::GenerationCategory category;
	category.id = "category";
	HighResMvp::GenerationInput input;
	input.id = "file";
	input.source.path = "missing.png";
	input.type = HighResMvp::GenerationInputType::IMAGE;
	category.files.push_back(input);
	job.categories.push_back(category);

	TestGenerationEvents events;
	HighResPipeline::CancellationToken cancellation;
	HighResMvp::GenerationWorkerClient client(workerExecutable);
	const HighResMvp::GenerationRunSummary result =
		client.run(job, {}, events, cancellation);
	CHECK(result.exitCode != 0);
	CHECK(!events.events.empty());
}

void testWorkerProcessSuccess(
	const std::filesystem::path & directory,
	const std::filesystem::path & workerExecutable
)
{
	std::vector<unsigned char> pixels(4 * 4 * 4, 127);
	for(size_t offset = 3; offset < pixels.size(); offset += 4)
		pixels[offset] = 255;
	std::string error;
	CHECK(HighResMvp::writePngFile(
		directory / "pipe-source.png",
		pixels,
		4,
		4,
		8,
		error
	));

	HighResMvp::GenerationJob job;
	job.baseDirectory = directory;
	job.output.directory = "pipe-output";
	job.generation.scales = {2};
	job.generation.realesrgan.gpuDevice = 0;

	HighResMvp::GenerationCategory category;
	category.id = "pipe";
	HighResMvp::GenerationInput input;
	input.id = "pipe-image";
	input.source.path = "pipe-source.png";
	input.type = HighResMvp::GenerationInputType::IMAGE;
	input.scales = {2};
	category.files.push_back(input);
	job.categories.push_back(category);

	TestGenerationEvents events;
	HighResPipeline::CancellationToken cancellation;
	HighResMvp::GenerationWorkerClient client(workerExecutable);
	const HighResMvp::GenerationRunSummary result =
		client.run(job, {}, events, cancellation);
	CHECK(result.exitCode == 0);
	CHECK(result.generated == 1);
	CHECK(std::any_of(
		events.events.begin(),
		events.events.end(),
		[](const HighResMvp::GenerationEvent & event)
		{
			return event.kind == HighResMvp::GenerationEventKind::RESOURCE_GENERATED;
		}
	));

	HighResMvp::DecodedImage output;
	CHECK(HighResMvp::decodeImage(
		directory / "pipe-output/content/DATA2X/GENERIC/pipe-source.PNG",
		output,
		error
	));
	CHECK(output.width == 8);
	CHECK(output.height == 8);
}

void testWorkerProcessCancel(
	const std::filesystem::path & directory,
	const std::filesystem::path & workerExecutable
)
{
	std::vector<unsigned char> pixels(4 * 4 * 4, 100);
	for(size_t offset = 3; offset < pixels.size(); offset += 4)
		pixels[offset] = 255;
	std::string error;
	CHECK(HighResMvp::writePngFile(
		directory / "cancel-source.png",
		pixels,
		4,
		4,
		8,
		error
	));

	HighResMvp::GenerationJob job;
	job.baseDirectory = directory;
	job.output.directory = "cancel-output";
	job.generation.scales = {2};

	HighResMvp::GenerationCategory category;
	category.id = "cancel";
	HighResMvp::GenerationInput input;
	input.id = "cancel-image";
	input.source.path = "cancel-source.png";
	input.type = HighResMvp::GenerationInputType::IMAGE;
	input.scales = {2};
	category.files.push_back(input);
	job.categories.push_back(category);

	TestGenerationEvents events;
	HighResPipeline::CancellationToken cancellation;
	cancellation.cancel();
	HighResMvp::GenerationWorkerClient client(workerExecutable);
	const HighResMvp::GenerationRunSummary result =
		client.run(job, {}, events, cancellation);
	CHECK(result.cancelled);
	CHECK(result.exitCode == 130);
}

void testZipWriter(const std::filesystem::path & directory)
{
	const std::filesystem::path firstPath = directory / "first.zip";
	const std::filesystem::path secondPath = directory / "second.zip";
	std::vector<HighResMvp::ZipEntry> entries{
		{"DATA4X/B.PNG", {2, 3, 4}},
		{"DATA4X/A.PNG", {1, 1, 1, 1}},
	};
	std::string error;
	CHECK(HighResMvp::writeDeterministicZip(firstPath, entries, error));
	std::reverse(entries.begin(), entries.end());
	CHECK(HighResMvp::writeDeterministicZip(secondPath, entries, error));

	std::ifstream first(firstPath, std::ios::binary);
	std::ifstream second(secondPath, std::ios::binary);
	const std::vector<unsigned char> firstBytes{
		std::istreambuf_iterator<char>(first),
		std::istreambuf_iterator<char>()
	};
	const std::vector<unsigned char> secondBytes{
		std::istreambuf_iterator<char>(second),
		std::istreambuf_iterator<char>()
	};
	CHECK(firstBytes == secondBytes);
	CHECK(firstBytes.size() > 22);
	CHECK(firstBytes[0] == 0x50);
	CHECK(firstBytes[1] == 0x4b);
	CHECK(firstBytes[8] == 8);
	CHECK(firstBytes[firstBytes.size() - 22] == 0x50);
	CHECK(firstBytes[firstBytes.size() - 21] == 0x4b);
}

void testUtf8Paths()
{
	const std::filesystem::path path =
		HighResMvp::pathFromUtf8("content/castle/\xE5\x9F\x8E\xE5\xA0\xA1.PNG");
	CHECK(path.filename().wstring() == L"\u57ce\u5821.PNG");
}
}

int main(int argc, char ** argv)
{
	const std::filesystem::path directory =
		std::filesystem::temp_directory_path() / "vcmi-realesrgan-core-test";
	try
	{
		std::filesystem::remove_all(directory);
		std::filesystem::create_directories(directory);
		testPcxDecode(directory);
		testAreaResize();
		testPngRoundTrip(directory);
		testHashing();
		testDefDecode(directory);
		testLodEntry(directory);
		testManifestParsing(directory);
		testTypedGenerationService(directory);
		testWorkerProtocol();
		testControlFrame();
		if(argc > 1)
		{
			testWorkerProcessClient(directory, argv[1]);
			testWorkerProcessCancel(directory, argv[1]);
		}
		if(argc > 2 && std::string(argv[2]) == "--gpu-smoke")
			testWorkerProcessSuccess(directory, argv[1]);
		testZipWriter(directory);
		testUtf8Paths();
		std::filesystem::remove_all(directory);
		std::cout << "[PASS] core generator tests\n";
		return 0;
	}
	catch(const std::exception & exception)
	{
		std::filesystem::remove_all(directory);
		std::cerr << "[FAIL] " << exception.what() << '\n';
		return 1;
	}
}
