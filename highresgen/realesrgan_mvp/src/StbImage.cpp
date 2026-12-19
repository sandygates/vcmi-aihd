/*
 * StbImage.cpp, part of VCMI engine
 *
 * Authors: listed in file AUTHORS in main folder
 *
 * License: GNU General Public License v2.0 or later
 * Full text of license available in license.txt file, in main folder
 *
 */
#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace
{
unsigned char * zlibCompressForStb(
	unsigned char * data,
	int dataLen,
	int * outLen,
	int quality
)
{
	if(data == nullptr || dataLen < 0 || outLen == nullptr)
		return nullptr;

	// Use linked Release zlib instead of stb's unoptimized built-in deflate.
	const int level = std::clamp(quality, 1, 4);
	uLongf bound = compressBound(static_cast<uLong>(dataLen));
	auto * buffer = static_cast<unsigned char *>(std::malloc(bound));
	if(buffer == nullptr)
		return nullptr;

	if(compress2(
		buffer,
		&bound,
		data,
		static_cast<uLong>(dataLen),
		level
	) != Z_OK)
	{
		std::free(buffer);
		return nullptr;
	}

	*outLen = static_cast<int>(bound);
	return buffer;
}

unsigned int zlibCrc32ForStb(unsigned char * buffer, int len)
{
	return static_cast<unsigned int>(
		crc32(0L, buffer, static_cast<uInt>(len))
	);
}
}

#define STBIW_ZLIB_COMPRESS zlibCompressForStb
#define STBIW_CRC32 zlibCrc32ForStb

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION

#include "stb_image.h"
#include "stb_image_write.h"
