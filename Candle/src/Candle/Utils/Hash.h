#pragma once

#include <cstdint>
#include <cstddef>

namespace Candle::Hash {

	// Arbitrary seed for hashing, can be changed to a different value if needed 
	// TODO: May allow this to be set at runtime
	constexpr uint64_t kHashSeed = 0xDEADBEEFCAFEBABE;

	uint64_t HH3_Hash64(const void* data, size_t length, uint64_t seed = kHashSeed);

}