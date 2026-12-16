/*
 * RealESRGANUpscaler.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include "RealESRGANUpscaler.h"

#include <QDir>
#include <QFileInfo>
#include <QThread>

#include <algorithm>
#include <cmath>
#include <mutex>
#include <vector>

#include "gpu.h"
#include "net.h"

namespace
{
constexpr int scaleFactor = 4;
constexpr int tileSize = 256;
constexpr int tilePadding = 10;

QImage bleedTransparentColors(const QImage & source)
{
	const int width = source.width();
	const int height = source.height();
	if(width <= 0 || height <= 0)
		return source;

	const size_t pixelCount = static_cast<size_t>(width) * height;
	bool hasTransparent = false;
	bool hasVisible = false;
	for(int y = 0; y < height; ++y)
	{
		const uchar * row = source.constScanLine(y);
		for(int x = 0; x < width; ++x)
		{
			if(row[x * 4 + 3] == 0)
				hasTransparent = true;
			else
				hasVisible = true;
		}
	}
	if(!hasTransparent || !hasVisible)
		return source;

	QImage output = source.copy();
	std::vector<uchar> filled(pixelCount, 0);
	std::vector<int> queue;
	queue.reserve(pixelCount);
	static constexpr int offsets[8][2] = {
		{-1, -1}, {0, -1}, {1, -1},
		{-1,  0},          {1,  0},
		{-1,  1}, {0,  1}, {1,  1},
	};
	for(int y = 0; y < height; ++y)
	{
		const uchar * row = output.constScanLine(y);
		for(int x = 0; x < width; ++x)
		{
			if(row[x * 4 + 3] == 0)
				continue;
			bool boundary = false;
			for(const auto & offset : offsets)
			{
				const int nx = x + offset[0];
				const int ny = y + offset[1];
				if(nx < 0 || nx >= width || ny < 0 || ny >= height)
					continue;
				if(output.constScanLine(ny)[nx * 4 + 3] == 0)
				{
					boundary = true;
					break;
				}
			}
			if(boundary)
				queue.push_back(y * width + x);
		}
	}

	for(size_t head = 0; head < queue.size(); ++head)
	{
		const int index = queue[head];
		const int x = index % width;
		const int y = index / width;
		const uchar * parent = output.constScanLine(y) + x * 4;
		const uchar red = parent[0];
		const uchar green = parent[1];
		const uchar blue = parent[2];
		for(const auto & offset : offsets)
		{
			const int nx = x + offset[0];
			const int ny = y + offset[1];
			if(nx < 0 || nx >= width || ny < 0 || ny >= height)
				continue;
			const int neighbor = ny * width + nx;
			if(filled[neighbor] != 0)
				continue;
			uchar * target = output.scanLine(ny) + nx * 4;
			if(target[3] != 0)
				continue;
			target[0] = red;
			target[1] = green;
			target[2] = blue;
			filled[neighbor] = 1;
			queue.push_back(neighbor);
		}
	}
	return output;
}
}

struct RealESRGANUpscaler::Impl
{
	ncnn::Net net;
	bool ready = false;
	bool cpu = false;
	int threads = 1;
	int deviceIndex = -1;
	QString loadedModelDirectory;
	QString loadedModelName;
	int loadedGpuDevice = -2;
	QString paramPath;
	QString modelPath;
	QString fallbackReason;
	std::mutex runMutex;

	bool loadNetwork(bool useVulkan, int gpuDeviceIndex, int threadCount, QString & error)
	{
		net.clear();
		net.opt = ncnn::Option();
		net.opt.use_vulkan_compute = useVulkan;
		net.opt.num_threads = threadCount;
		threads = threadCount;
		if(useVulkan)
		{
			net.opt.use_fp16_packed = true;
			net.opt.use_fp16_storage = true;
			net.opt.use_fp16_arithmetic = true;
			net.set_vulkan_device(gpuDeviceIndex);
		}
		else
		{
			net.opt.use_fp16_packed = false;
			net.opt.use_fp16_storage = false;
			net.opt.use_fp16_arithmetic = false;
		}

		if(net.load_param(paramPath.toUtf8().constData()) != 0)
		{
			error = QStringLiteral("Failed to load ncnn parameter file: %1").arg(paramPath);
			net.clear();
			return false;
		}
		if(net.load_model(modelPath.toUtf8().constData()) != 0)
		{
			error = QStringLiteral("Failed to load ncnn model file: %1").arg(modelPath);
			net.clear();
			return false;
		}
		return true;
	}

	bool run(const QImage & source, QImage & output, QString & error, const CancellationCheck & isCanceled)
	{
		QImage rgba = source.convertToFormat(QImage::Format_RGBA8888);
		if(rgba.isNull())
		{
			error = QStringLiteral("Failed to convert input image to RGBA");
			return false;
		}
		rgba = bleedTransparentColors(rgba);

		QImage result(rgba.width() * scaleFactor, rgba.height() * scaleFactor, QImage::Format_RGB888);
		if(result.isNull())
		{
			error = QStringLiteral("Failed to allocate X4 output image");
			return false;
		}

		for(int tileY = 0; tileY < rgba.height(); tileY += tileSize)
		{
			for(int tileX = 0; tileX < rgba.width(); tileX += tileSize)
			{
				if(isCanceled && isCanceled())
				{
					error = QStringLiteral("Canceled");
					return false;
				}

				const int expandedLeft = std::max(0, tileX - tilePadding);
				const int expandedTop = std::max(0, tileY - tilePadding);
				const int expandedRight = std::min(rgba.width(), tileX + tileSize + tilePadding);
				const int expandedBottom = std::min(rgba.height(), tileY + tileSize + tilePadding);

				const QRect expandedRect(
					expandedLeft,
					expandedTop,
					expandedRight - expandedLeft,
					expandedBottom - expandedTop
				);
				const QImage tile = rgba.copy(expandedRect);
				if(tile.isNull())
				{
					error = QStringLiteral("Failed to crop source tile");
					return false;
				}

				ncnn::Mat input = ncnn::Mat::from_pixels(
					tile.constBits(),
					ncnn::Mat::PIXEL_RGBA2RGB,
					tile.width(),
					tile.height()
				);
				const float normalization[3] = {1.0f / 255.0f, 1.0f / 255.0f, 1.0f / 255.0f};
				input.substract_mean_normalize(nullptr, normalization);

				ncnn::Extractor extractor = net.create_extractor();
				extractor.input("data", input);
				ncnn::Mat tileOutput;
				if(extractor.extract("output", tileOutput) != 0)
				{
					error = QStringLiteral("Real-ESRGAN inference failed");
					return false;
				}
				if(isCanceled && isCanceled())
				{
					error = QStringLiteral("Canceled");
					return false;
				}
				if(tileOutput.w != tile.width() * scaleFactor || tileOutput.h != tile.height() * scaleFactor)
				{
					error = QStringLiteral("Real-ESRGAN returned an unexpected output size");
					return false;
				}

				const int destinationX = tileX * scaleFactor;
				const int destinationY = tileY * scaleFactor;
				const int copyWidth = std::min(tileSize, rgba.width() - tileX) * scaleFactor;
				const int copyHeight = std::min(tileSize, rgba.height() - tileY) * scaleFactor;
				const int sourceOffsetX = (tileX - expandedLeft) * scaleFactor;
				const int sourceOffsetY = (tileY - expandedTop) * scaleFactor;

				for(int channel = 0; channel < 3; ++channel)
				{
					const float * values = tileOutput.channel(channel);
					for(int y = 0; y < copyHeight; ++y)
					{
						uchar * destination = result.scanLine(destinationY + y) + destinationX * 3;
						const float * sourceRow = values + static_cast<size_t>(sourceOffsetY + y) * tileOutput.w + sourceOffsetX;
						for(int x = 0; x < copyWidth; ++x)
						{
							destination[x * 3 + channel] = static_cast<uchar>(
								std::clamp(std::lround(sourceRow[x] * 255.0f), 0L, 255L)
							);
						}
					}
				}
			}
		}

		output = std::move(result);
		return true;
	}
};

RealESRGANUpscaler::RealESRGANUpscaler()
	: impl(std::make_unique<Impl>())
{
}

RealESRGANUpscaler::~RealESRGANUpscaler() = default;

bool RealESRGANUpscaler::load(const QString & modelDirectory, QString & error)
{
	return load(
		modelDirectory,
		QStringLiteral("realesrgan-x4plus"),
		-1,
		error
	);
}

bool RealESRGANUpscaler::load(
	const QString & modelDirectory,
	const QString & modelName,
	int gpuDevice,
	QString & error
)
{
	const QDir directory(modelDirectory);
	const QString normalizedDirectory = directory.absolutePath();
	if(impl->ready
		&& impl->loadedModelDirectory == normalizedDirectory
		&& impl->loadedModelName == modelName
		&& impl->loadedGpuDevice == gpuDevice)
	{
		return true;
	}

	impl->ready = false;
	impl->cpu = false;
	impl->threads = 1;
	impl->loadedModelDirectory.clear();
	impl->loadedModelName.clear();
	impl->loadedGpuDevice = -2;
	impl->fallbackReason.clear();
	impl->net.clear();

	impl->paramPath = directory.filePath(modelName + QStringLiteral(".param"));
	impl->modelPath = directory.filePath(modelName + QStringLiteral(".bin"));
	if(!QFileInfo::exists(impl->paramPath) || !QFileInfo::exists(impl->modelPath))
	{
		error = QStringLiteral("Real-ESRGAN model files are missing in %1").arg(modelDirectory);
		return false;
	}

	const QString requestedDevice = qEnvironmentVariable("VCMI_HD_REALESRGAN_DEVICE").trimmed().toLower();
	const bool forceCpu = requestedDevice == QStringLiteral("cpu");
	const bool requireGpu = requestedDevice == QStringLiteral("gpu")
		|| requestedDevice == QStringLiteral("vulkan");
	QString gpuError;

	if(!forceCpu)
	{
		static std::once_flag gpuInstance;
		static int gpuInstanceResult = -1;
		std::call_once(gpuInstance, []()
		{
			gpuInstanceResult = ncnn::create_gpu_instance();
		});

		if(gpuInstanceResult != 0)
			gpuError = QStringLiteral("Failed to initialize Vulkan");
		else if(ncnn::get_gpu_count() <= 0)
			gpuError = QStringLiteral("No Vulkan GPU was found for Real-ESRGAN");
		else
		{
			int gpuDeviceIndex = gpuDevice >= 0
				? gpuDevice
				: ncnn::get_default_gpu_index();
			if(gpuDevice >= 0)
			{
				if(gpuDevice >= ncnn::get_gpu_count())
				{
					gpuError = QStringLiteral(
						"Vulkan GPU index %1 is out of range"
					).arg(gpuDevice);
					if(requireGpu)
					{
						error = gpuError;
						return false;
					}
					impl->fallbackReason = gpuError;
				}
			}
			else
			{
				for(int index = 0; index < ncnn::get_gpu_count(); ++index)
				{
					if(ncnn::get_gpu_info(index).type() == 0)
					{
						gpuDeviceIndex = index;
						break;
					}
				}
			}

			if(impl->fallbackReason.isEmpty()
				&& impl->loadNetwork(true, gpuDeviceIndex, 1, gpuError))
			{
				impl->cpu = false;
				impl->deviceIndex = gpuDeviceIndex;
				impl->ready = true;
				impl->loadedModelDirectory = normalizedDirectory;
				impl->loadedModelName = modelName;
				impl->loadedGpuDevice = gpuDevice;
				return true;
			}
		}

		if(requireGpu)
		{
			error = gpuError;
			return false;
		}
		impl->fallbackReason = gpuError;
	}
	else
	{
		impl->fallbackReason = QStringLiteral("Forced by VCMI_HD_REALESRGAN_DEVICE=cpu");
	}

	const int cpuThreadCount = std::clamp(QThread::idealThreadCount(), 1, 4);
	QString cpuError;
	if(!impl->loadNetwork(false, -1, cpuThreadCount, cpuError))
	{
		error = impl->fallbackReason.isEmpty()
			? cpuError
			: QStringLiteral("%1; CPU fallback failed: %2").arg(impl->fallbackReason, cpuError);
		return false;
	}

	impl->cpu = true;
	impl->deviceIndex = -1;
	impl->ready = true;
	impl->loadedModelDirectory = normalizedDirectory;
	impl->loadedModelName = modelName;
	impl->loadedGpuDevice = gpuDevice;
	return true;
}

bool RealESRGANUpscaler::isReady() const
{
	return impl->ready;
}

bool RealESRGANUpscaler::isCpu() const
{
	return impl->ready && impl->cpu;
}

int RealESRGANUpscaler::threadCount() const
{
	return impl->threads;
}

QString RealESRGANUpscaler::deviceName() const
{
	if(!impl->ready)
		return {};
	if(impl->cpu)
		return QStringLiteral("CPU");
	if(impl->deviceIndex < 0 || impl->deviceIndex >= ncnn::get_gpu_count())
		return {};
	return QString::fromUtf8(ncnn::get_gpu_info(impl->deviceIndex).device_name());
}

QString RealESRGANUpscaler::fallbackReason() const
{
	return impl->fallbackReason;
}

QImage RealESRGANUpscaler::upscale(const QImage & source, QString & error, const CancellationCheck & isCanceled)
{
	if(!impl->ready)
	{
		error = QStringLiteral("Real-ESRGAN backend is not initialized");
		return {};
	}

	const std::lock_guard<std::mutex> lock(impl->runMutex);
	QImage result;
	if(!impl->run(source, result, error, isCanceled))
		return {};
	return result;
}
