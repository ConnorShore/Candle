#include "cdlpch.h"
#include "Hash.h"

// The only TU that includes xxhash.h, so its implementation isn't compiled into every file that hashes
#define XXH_INLINE_ALL
#include <xxhash.h>

namespace Candle::Hash {

	uint64_t HH3_Hash64(const void* data, size_t length, uint64_t seed)
	{
		return XXH3_64bits_withSeed(data, length, seed);
	}

}
