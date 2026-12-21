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
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <limits>
#include <mutex>
#include <shared_mutex>
#include <utility>
#include <vector>

#include "gpu.h"
#include "net.h"

namespace
{
constexpr int scaleFactor = 4;
constexpr int minFallbackTileSize = 128;
constexpr int defaultTileSize = 256;
constexpr int mediumTileSize = 384;
constexpr int largeTileSize = 464;
constexpr int tilePadding = 10;
constexpr int transparentCropPadding = 16;
constexpr int transparentCropAlignment = 16;
constexpr int64_t smallTilePixelThreshold = 128 * 128;
constexpr int64_t mediumTilePixelThreshold = 256 * 256;
constexpr uint32_t largeHeapBudgetMb = 6000;
constexpr uint32_t mediumHeapBudgetMb = 3500;
constexpr int allocatorClearShapeChangeThreshold = 4;

inline unsigned char floatChannelToByte(float value)
{
	const float scaled = value * 255.0f + 0.5f;
	if(scaled <= 0.0f)
		return 0;
	if(scaled >= 255.0f)
		return 255;
	return static_cast<unsigned char>(scaled);
}

struct TransparentCropBounds
{
	int x = 0;
	int y = 0;
	int width = 0;
	int height = 0;
	bool hasTransparent = false;
	bool hasVisible = false;
};

TransparentCropBounds computeTransparentCropBounds(
	const unsigned char * source,
	int width,
	int height,
	int stride
)
{
	TransparentCropBounds bounds;
	if(source == nullptr || width <= 0 || height <= 0 || stride < width * 4)
		return bounds;

	int minX = width;
	int minY = height;
	int maxX = -1;
	int maxY = -1;
	for(int y = 0; y < height; ++y)
	{
		const unsigned char * row = source + static_cast<size_t>(y) * stride;
		for(int x = 0; x < width; ++x)
		{
			if(row[x * 4 + 3] == 0)
			{
				bounds.hasTransparent = true;
			}
			else
			{
				bounds.hasVisible = true;
				minX = std::min(minX, x);
				minY = std::min(minY, y);
				maxX = std::max(maxX, x);
				maxY = std::max(maxY, y);
			}
		}
	}

	if(!bounds.hasVisible)
		return bounds;

	if(!bounds.hasTransparent)
	{
		bounds.width = width;
		bounds.height = height;
		return bounds;
	}

	int cropX = std::max(0, minX - transparentCropPadding);
	int cropY = std::max(0, minY - transparentCropPadding);
	int cropRight = std::min(width, maxX + 1 + transparentCropPadding);
	int cropBottom = std::min(height, maxY + 1 + transparentCropPadding);

	// Snap cropped dimensions to 16-pixel steps so adjacent animation frames
	// reuse Vulkan allocator slabs instead of clearing on minor bbox jitter.
	const auto alignSpan = [](int & start, int & end, int limit)
	{
		const int remainder = (end - start) % transparentCropAlignment;
		if(remainder == 0)
			return;
		const int extra = transparentCropAlignment - remainder;
		const int padAfter = std::min(extra, limit - end);
		end += padAfter;
		const int remaining = extra - padAfter;
		if(remaining > 0)
			start = std::max(0, start - remaining);
	};
	alignSpan(cropX, cropRight, width);
	alignSpan(cropY, cropBottom, height);

	bounds.x = cropX;
	bounds.y = cropY;
	bounds.width = cropRight - cropX;
	bounds.height = cropBottom - cropY;
	return bounds;
}

void zeroOuterMargins(
	unsigned char * destinationPixels,
	int fullWidth,
	int fullHeight,
	size_t destinationStride,
	int destinationChannels,
	const TransparentCropBounds & bounds
)
{
	const int outWidth = fullWidth * scaleFactor;
	const int outHeight = fullHeight * scaleFactor;
	const size_t fullRowBytes =
		static_cast<size_t>(outWidth) * destinationChannels;
	const int cropTop = bounds.y * scaleFactor;
	const int cropBottom = (bounds.y + bounds.height) * scaleFactor;
	const size_t leftBytes =
		static_cast<size_t>(bounds.x) * scaleFactor * destinationChannels;
	const size_t rightOffset =
		static_cast<size_t>(bounds.x + bounds.width)
		* scaleFactor
		* destinationChannels;
	const size_t rightBytes = fullRowBytes - rightOffset;

	for(int y = 0; y < cropTop; ++y)
	{
		std::memset(
			destinationPixels + static_cast<size_t>(y) * destinationStride,
			0,
			fullRowBytes
		);
	}
	for(int y = cropTop; y < cropBottom; ++y)
	{
		unsigned char * row =
			destinationPixels + static_cast<size_t>(y) * destinationStride;
		if(leftBytes > 0)
			std::memset(row, 0, leftBytes);
		if(rightBytes > 0)
			std::memset(row + rightOffset, 0, rightBytes);
	}
	for(int y = cropBottom; y < outHeight; ++y)
	{
		std::memset(
			destinationPixels + static_cast<size_t>(y) * destinationStride,
			0,
			fullRowBytes
		);
	}
}

bool bleedTransparentColors(
	const unsigned char * source,
	int stride,
	const TransparentCropBounds & bounds,
	std::vector<unsigned char> & output
)
{
	if(source == nullptr
		|| !bounds.hasTransparent
		|| !bounds.hasVisible
		|| bounds.width <= 0
		|| bounds.height <= 0
		|| stride < (bounds.x + bounds.width) * 4)
	{
		return false;
	}

	const int width = bounds.width;
	const int height = bounds.height;
	const size_t pixelCount = static_cast<size_t>(width) * height;
	const size_t rowBytes = static_cast<size_t>(width) * 4;
	output.resize(pixelCount * 4);
	bool hasTransparentInCrop = false;
	for(int y = 0; y < height; ++y)
	{
		const unsigned char * srcRow =
			source
			+ static_cast<size_t>(bounds.y + y) * stride
			+ static_cast<size_t>(bounds.x) * 4;
		unsigned char * dstRow = output.data() + static_cast<size_t>(y) * rowBytes;
		std::memcpy(dstRow, srcRow, rowBytes);
		if(!hasTransparentInCrop)
		{
			for(int x = 0; x < width; ++x)
			{
				if(dstRow[x * 4 + 3] == 0)
				{
					hasTransparentInCrop = true;
					break;
				}
			}
		}
	}
	if(!hasTransparentInCrop)
		return true;

	std::vector<unsigned char> filled(pixelCount, 0);
	std::vector<int> queue;
	queue.reserve(pixelCount);
	static constexpr int offsets[8][2] = {
		{-1, -1}, {0, -1}, {1, -1},
		{-1,  0},          {1,  0},
		{-1,  1}, {0,  1}, {1,  1},
	};

	unsigned char * data = output.data();
	for(int y = 0; y < height; ++y)
	{
		const unsigned char * row = data + static_cast<size_t>(y) * rowBytes;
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
				if(data[(static_cast<size_t>(ny) * width + nx) * 4 + 3] == 0)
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
		const unsigned char * parent = data + static_cast<size_t>(index) * 4;
		const unsigned char red = parent[0];
		const unsigned char green = parent[1];
		const unsigned char blue = parent[2];
		for(const auto & offset : offsets)
		{
			const int nx = x + offset[0];
			const int ny = y + offset[1];
			if(nx < 0 || nx >= width || ny < 0 || ny >= height)
				continue;
			const int neighbor = ny * width + nx;
			if(filled[neighbor] != 0)
				continue;
			unsigned char * target = data + static_cast<size_t>(neighbor) * 4;
			if(target[3] != 0)
				continue;
			target[0] = red;
			target[1] = green;
			target[2] = blue;
			filled[neighbor] = 1;
			queue.push_back(neighbor);
		}
	}
	return true;
}

void writeTileOutput(
	const ncnn::Mat & tileOutput,
	unsigned char * destinationBase,
	size_t destinationStride,
	int destinationChannels,
	int destinationX,
	int destinationY,
	int sourceOffsetX,
	int sourceOffsetY,
	int copyWidth,
	int copyHeight
)
{
	const float * redPlane = tileOutput.channel(0);
	const float * greenPlane = tileOutput.channel(1);
	const float * bluePlane = tileOutput.channel(2);
	const size_t planeStride = static_cast<size_t>(tileOutput.w);

	for(int y = 0; y < copyHeight; ++y)
	{
		const size_t sourceRowOffset =
			static_cast<size_t>(sourceOffsetY + y) * planeStride + sourceOffsetX;
		const float * redRow = redPlane + sourceRowOffset;
		const float * greenRow = greenPlane + sourceRowOffset;
		const float * blueRow = bluePlane + sourceRowOffset;
		unsigned char * destination =
			destinationBase
			+ static_cast<size_t>(destinationY + y) * destinationStride
			+ static_cast<size_t>(destinationX) * destinationChannels;

		if(destinationChannels == 4)
		{
			for(int x = 0; x < copyWidth; ++x)
			{
				destination[0] = floatChannelToByte(redRow[x]);
				destination[1] = floatChannelToByte(greenRow[x]);
				destination[2] = floatChannelToByte(blueRow[x]);
				destination[3] = 255;
				destination += 4;
			}
		}
		else
		{
			for(int x = 0; x < copyWidth; ++x)
			{
				destination[0] = floatChannelToByte(redRow[x]);
				destination[1] = floatChannelToByte(greenRow[x]);
				destination[2] = floatChannelToByte(blueRow[x]);
				destination += 3;
			}
		}
	}
}

class InferenceGate
{
public:
	class Permit
	{
	public:
		Permit() = default;
		Permit(InferenceGate * owner, int count, int slotIndex)
			: owner(owner)
			, count(count)
			, slotIndex(slotIndex)
		{}
		~Permit()
		{
			release();
		}
		Permit(const Permit &) = delete;
		Permit & operator=(const Permit &) = delete;
		Permit(Permit && other) noexcept
			: owner(std::exchange(other.owner, nullptr))
			, count(std::exchange(other.count, 0))
			, slotIndex(std::exchange(other.slotIndex, -1))
		{}
		Permit & operator=(Permit && other) noexcept
		{
			if(this != &other)
			{
				release();
				owner = std::exchange(other.owner, nullptr);
				count = std::exchange(other.count, 0);
				slotIndex = std::exchange(other.slotIndex, -1);
			}
			return *this;
		}

		int slot() const
		{
			return slotIndex;
		}

		void release()
		{
			if(owner != nullptr && count > 0)
			{
				owner->release(count, slotIndex);
				owner = nullptr;
				count = 0;
				slotIndex = -1;
			}
		}

	private:
		InferenceGate * owner = nullptr;
		int count = 0;
		int slotIndex = -1;
	};

	void reset(int permits)
	{
		std::lock_guard lock(mutex);
		capacity = std::max(1, permits);
		available = capacity;
		slotBusy.assign(static_cast<size_t>(capacity), false);
	}

	int maxPermits() const
	{
		std::lock_guard lock(mutex);
		return capacity;
	}

	bool acquire(
		int requested,
		const RealESRGANUpscaler::CancellationCheck & isCanceled,
		Permit & outPermit
	)
	{
		std::unique_lock lock(mutex);
		const int cost = std::clamp(requested, 1, capacity);
		int chosenSlot = -1;
		while(true)
		{
			if(available >= cost)
			{
				for(int index = 0; index < static_cast<int>(slotBusy.size()); ++index)
				{
					if(!slotBusy[static_cast<size_t>(index)])
					{
						chosenSlot = index;
						break;
					}
				}
				if(chosenSlot >= 0)
					break;
			}
			if(isCanceled && isCanceled())
				return false;
			cv.wait_for(lock, std::chrono::milliseconds(10));
		}
		if(isCanceled && isCanceled())
			return false;
		available -= cost;
		slotBusy[static_cast<size_t>(chosenSlot)] = true;
		outPermit = Permit(this, cost, chosenSlot);
		return true;
	}

private:
	void release(int count, int slotIndex)
	{
		{
			std::lock_guard lock(mutex);
			if(slotIndex >= 0 && slotIndex < static_cast<int>(slotBusy.size()))
				slotBusy[static_cast<size_t>(slotIndex)] = false;
			available += count;
		}
		cv.notify_all();
	}

	mutable std::mutex mutex;
	std::condition_variable cv;
	int capacity = 1;
	int available = 1;
	std::vector<bool> slotBusy = {false};
};
}

struct RealESRGANUpscaler::Impl
{
	struct AllocatorSlot
	{
		std::unique_ptr<ncnn::VkBlobAllocator> blobAllocator;
		std::unique_ptr<ncnn::VkStagingAllocator> stagingAllocator;
		int lastTileWidth = 0;
		int lastTileHeight = 0;
		int shapeChanges = 0;
		bool hadLargeTile = false;

		void clear()
		{
			if(blobAllocator)
				blobAllocator->clear();
			if(stagingAllocator)
				stagingAllocator->clear();
			lastTileWidth = 0;
			lastTileHeight = 0;
			shapeChanges = 0;
			hadLargeTile = false;
		}
	};

	ncnn::Net net;
	// Destroyed before net so Vulkan allocators release device memory while vkdev is valid.
	std::vector<AllocatorSlot> allocatorSlots;
	bool ready = false;
	bool cpu = false;
	int threads = 1;
	int deviceIndex = -1;
	int tileSize = defaultTileSize;
	QString loadedModelDirectory;
	QString loadedModelName;
	int loadedGpuDevice = -2;
	QString paramPath;
	QString modelPath;
	QString fallbackReason;
	mutable std::shared_mutex stateMutex;
	InferenceGate inferenceGate;

	~Impl()
	{
		allocatorSlots.clear();
		net.clear();
	}

	bool loadNetwork(bool useVulkan, int gpuDeviceIndex, int threadCount, QString & error)
	{
		allocatorSlots.clear();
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

		int selectedTileSize = defaultTileSize;
		int selectedPermits = 1;
		if(useVulkan)
		{
			const ncnn::VulkanDevice * vkdev = net.vulkan_device();
			const uint32_t heapBudgetMb = vkdev ? vkdev->get_heap_budget() : 0;
			if(heapBudgetMb >= largeHeapBudgetMb)
			{
				selectedTileSize = largeTileSize;
				selectedPermits = 6;
			}
			else if(heapBudgetMb >= mediumHeapBudgetMb)
			{
				selectedTileSize = mediumTileSize;
				selectedPermits = 2;
			}
			if(vkdev != nullptr)
			{
				allocatorSlots.reserve(static_cast<size_t>(selectedPermits));
				for(int index = 0; index < selectedPermits; ++index)
				{
					AllocatorSlot slot;
					slot.blobAllocator = std::make_unique<ncnn::VkBlobAllocator>(vkdev);
					slot.stagingAllocator = std::make_unique<ncnn::VkStagingAllocator>(vkdev);
					allocatorSlots.push_back(std::move(slot));
				}
			}
		}
		tileSize = selectedTileSize;
		inferenceGate.reset(selectedPermits);
		return true;
	}

	bool extractTile(
		const ncnn::Mat & input,
		int tileWidth,
		int tileHeight,
		int slotIndex,
		bool largeTile,
		ncnn::Mat & tileOutput
	)
	{
		AllocatorSlot * slot =
			(!cpu && slotIndex >= 0 && slotIndex < static_cast<int>(allocatorSlots.size()))
				? &allocatorSlots[static_cast<size_t>(slotIndex)]
				: nullptr;
		if(slot != nullptr)
		{
			const bool shapeChanged =
				slot->lastTileWidth != 0
				&& (slot->lastTileWidth != tileWidth || slot->lastTileHeight != tileHeight);
			if(shapeChanged)
			{
				// Release cached Vulkan slabs when leaving a large tile or after varied shapes accumulate.
				++slot->shapeChanges;
				if(slot->hadLargeTile || slot->shapeChanges >= allocatorClearShapeChangeThreshold)
					slot->clear();
			}
		}

		ncnn::Extractor extractor = net.create_extractor();
		if(slot != nullptr)
		{
			extractor.set_blob_vkallocator(slot->blobAllocator.get());
			extractor.set_workspace_vkallocator(slot->blobAllocator.get());
			extractor.set_staging_vkallocator(slot->stagingAllocator.get());
		}
		extractor.input("data", input);
		const int status = extractor.extract("output", tileOutput);
		if(slot != nullptr)
		{
			slot->lastTileWidth = tileWidth;
			slot->lastTileHeight = tileHeight;
			if(largeTile)
				slot->hadLargeTile = true;
		}
		return status == 0;
	}

	bool runTiles(
		const unsigned char * inputPixels,
		int width,
		int height,
		int inputStride,
		unsigned char * destinationPixels,
		size_t destinationStride,
		int destinationChannels,
		int activeTileSize,
		QString & error,
		const CancellationCheck & isCanceled,
		bool & extractFailed
	)
	{
		extractFailed = false;
		const float normalization[3] = {1.0f / 255.0f, 1.0f / 255.0f, 1.0f / 255.0f};

		for(int tileY = 0; tileY < height; tileY += activeTileSize)
		{
			for(int tileX = 0; tileX < width; tileX += activeTileSize)
			{
				if(isCanceled && isCanceled())
				{
					error = QStringLiteral("Canceled");
					return false;
				}

				const int expandedLeft = std::max(0, tileX - tilePadding);
				const int expandedTop = std::max(0, tileY - tilePadding);
				const int expandedRight = std::min(width, tileX + activeTileSize + tilePadding);
				const int expandedBottom = std::min(height, tileY + activeTileSize + tilePadding);
				const int tileWidth = expandedRight - expandedLeft;
				const int tileHeight = expandedBottom - expandedTop;

				ncnn::Mat input = ncnn::Mat::from_pixels_roi(
					inputPixels,
					ncnn::Mat::PIXEL_RGBA2RGB,
					width,
					height,
					inputStride,
					expandedLeft,
					expandedTop,
					tileWidth,
					tileHeight
				);
				input.substract_mean_normalize(nullptr, normalization);

				const int64_t tilePixels = static_cast<int64_t>(tileWidth) * tileHeight;
				const bool largeTile = tilePixels > mediumTilePixelThreshold;
				const int gateCapacity = inferenceGate.maxPermits();
				// Large tiles hold all permits so only allocator slot 0 grows to large VRAM size.
				int permitCost = 1;
				if(largeTile)
					permitCost = gateCapacity;
				else if(tilePixels > smallTilePixelThreshold)
					permitCost = std::max(1, gateCapacity / 2);

				ncnn::Mat tileOutput;
				bool extracted = false;
				{
					InferenceGate::Permit permit;
					if(!inferenceGate.acquire(permitCost, isCanceled, permit))
					{
						error = QStringLiteral("Canceled");
						return false;
					}
					extracted = extractTile(
						input,
						tileWidth,
						tileHeight,
						permit.slot(),
						largeTile,
						tileOutput
					);
				}

				if(!extracted && !cpu && !(isCanceled && isCanceled()))
				{
					// Drain all concurrent slots, release cached Vulkan slabs, and retry solo.
					InferenceGate::Permit exclusivePermit;
					if(!inferenceGate.acquire(gateCapacity, isCanceled, exclusivePermit))
					{
						error = QStringLiteral("Canceled");
						return false;
					}
					for(AllocatorSlot & slot : allocatorSlots)
						slot.clear();
					tileOutput.release();
					extracted = extractTile(
						input,
						tileWidth,
						tileHeight,
						exclusivePermit.slot(),
						largeTile,
						tileOutput
					);
					if(!extracted)
					{
						for(AllocatorSlot & slot : allocatorSlots)
							slot.clear();
					}
				}

				if(!extracted)
				{
					extractFailed = true;
					error = QStringLiteral("Real-ESRGAN inference failed");
					return false;
				}
				if(isCanceled && isCanceled())
				{
					error = QStringLiteral("Canceled");
					return false;
				}
				if(tileOutput.w != tileWidth * scaleFactor
					|| tileOutput.h != tileHeight * scaleFactor
					|| tileOutput.c < 3)
				{
					error = QStringLiteral("Real-ESRGAN returned an unexpected output size");
					return false;
				}

				const int destinationX = tileX * scaleFactor;
				const int destinationY = tileY * scaleFactor;
				const int copyWidth = std::min(activeTileSize, width - tileX) * scaleFactor;
				const int copyHeight = std::min(activeTileSize, height - tileY) * scaleFactor;
				const int sourceOffsetX = (tileX - expandedLeft) * scaleFactor;
				const int sourceOffsetY = (tileY - expandedTop) * scaleFactor;

				writeTileOutput(
					tileOutput,
					destinationPixels,
					destinationStride,
					destinationChannels,
					destinationX,
					destinationY,
					sourceOffsetX,
					sourceOffsetY,
					copyWidth,
					copyHeight
				);
			}
		}

		return true;
	}

	bool run(
		const unsigned char * sourcePixels,
		int width,
		int height,
		int sourceStride,
		unsigned char * destinationPixels,
		size_t destinationStride,
		int destinationChannels,
		QString & error,
		const CancellationCheck & isCanceled
	)
	{
		if(sourcePixels == nullptr
			|| destinationPixels == nullptr
			|| width <= 0
			|| height <= 0
			|| sourceStride < width * 4
			|| (destinationChannels != 3 && destinationChannels != 4))
		{
			error = QStringLiteral("Invalid input image buffer");
			return false;
		}

		const TransparentCropBounds bounds = computeTransparentCropBounds(
			sourcePixels,
			width,
			height,
			sourceStride
		);
		if(!bounds.hasVisible)
		{
			const size_t outRowBytes =
				static_cast<size_t>(width) * scaleFactor * destinationChannels;
			const int outHeight = height * scaleFactor;
			for(int y = 0; y < outHeight; ++y)
			{
				std::memset(
					destinationPixels + static_cast<size_t>(y) * destinationStride,
					0,
					outRowBytes
				);
			}
			return true;
		}

		const bool cropped =
			bounds.x > 0
			|| bounds.y > 0
			|| bounds.width < width
			|| bounds.height < height;
		if(cropped)
		{
			zeroOuterMargins(
				destinationPixels,
				width,
				height,
				destinationStride,
				destinationChannels,
				bounds
			);
		}

		std::vector<unsigned char> bledPixels;
		const bool bled = bleedTransparentColors(
			sourcePixels,
			sourceStride,
			bounds,
			bledPixels
		);
		const unsigned char * inputPixels = bled
			? bledPixels.data()
			: sourcePixels
				+ static_cast<size_t>(bounds.y) * sourceStride
				+ static_cast<size_t>(bounds.x) * 4;
		const int inputStride = bled ? bounds.width * 4 : sourceStride;
		unsigned char * cropDestination =
			destinationPixels
			+ static_cast<size_t>(bounds.y) * scaleFactor * destinationStride
			+ static_cast<size_t>(bounds.x) * scaleFactor * destinationChannels;

		int activeTileSize = std::max(defaultTileSize, tileSize);
		while(true)
		{
			bool extractFailed = false;
			if(runTiles(
				inputPixels,
				bounds.width,
				bounds.height,
				inputStride,
				cropDestination,
				destinationStride,
				destinationChannels,
				activeTileSize,
				error,
				isCanceled,
				extractFailed
			))
			{
				return true;
			}
			if(!extractFailed || cpu || (isCanceled && isCanceled()) || activeTileSize <= minFallbackTileSize)
				return false;
			activeTileSize = std::max(minFallbackTileSize, activeTileSize / 2);
		}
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
	const std::unique_lock lock(impl->stateMutex);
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
	impl->tileSize = defaultTileSize;
	impl->loadedModelDirectory.clear();
	impl->loadedModelName.clear();
	impl->loadedGpuDevice = -2;
	impl->fallbackReason.clear();
	impl->allocatorSlots.clear();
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
	const std::shared_lock lock(impl->stateMutex);
	return impl->ready;
}

bool RealESRGANUpscaler::isCpu() const
{
	const std::shared_lock lock(impl->stateMutex);
	return impl->ready && impl->cpu;
}

int RealESRGANUpscaler::threadCount() const
{
	const std::shared_lock lock(impl->stateMutex);
	return impl->threads;
}

QString RealESRGANUpscaler::deviceName() const
{
	const std::shared_lock lock(impl->stateMutex);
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
	const std::shared_lock lock(impl->stateMutex);
	return impl->fallbackReason;
}

QImage RealESRGANUpscaler::upscale(const QImage & source, QString & error, const CancellationCheck & isCanceled)
{
	const std::shared_lock lock(impl->stateMutex);
	if(!impl->ready)
	{
		error = QStringLiteral("Real-ESRGAN backend is not initialized");
		return {};
	}

	QImage rgba = source.format() == QImage::Format_RGBA8888
		? source
		: source.convertToFormat(QImage::Format_RGBA8888);
	if(rgba.isNull())
	{
		error = QStringLiteral("Failed to convert input image to RGBA");
		return {};
	}

	QImage result(rgba.width() * scaleFactor, rgba.height() * scaleFactor, QImage::Format_RGB888);
	if(result.isNull())
	{
		error = QStringLiteral("Failed to allocate X4 output image");
		return {};
	}

	if(!impl->run(
		rgba.constBits(),
		rgba.width(),
		rgba.height(),
		rgba.bytesPerLine(),
		result.bits(),
		static_cast<size_t>(result.bytesPerLine()),
		3,
		error,
		isCanceled
	))
	{
		return {};
	}
	return result;
}

bool RealESRGANUpscaler::upscaleRgba(
	const unsigned char * sourcePixels,
	int width,
	int height,
	int sourceStride,
	std::vector<unsigned char> & outputPixels,
	QString & error,
	const CancellationCheck & isCanceled
)
{
	const std::shared_lock lock(impl->stateMutex);
	if(!impl->ready)
	{
		error = QStringLiteral("Real-ESRGAN backend is not initialized");
		return false;
	}
	if(sourcePixels == nullptr
		|| width <= 0
		|| height <= 0
		|| width > std::numeric_limits<int>::max() / scaleFactor
		|| height > std::numeric_limits<int>::max() / scaleFactor
		|| sourceStride < width * 4)
	{
		error = QStringLiteral("Invalid RGBA8 source image");
		return false;
	}

	const size_t outWidth = static_cast<size_t>(width) * scaleFactor;
	const size_t outHeight = static_cast<size_t>(height) * scaleFactor;
	outputPixels.resize(outWidth * outHeight * 4);

	return impl->run(
		sourcePixels,
		width,
		height,
		sourceStride,
		outputPixels.data(),
		outWidth * 4,
		4,
		error,
		isCanceled
	);
}
