#pragma once

#include "Asset.h"

#include <random>
#include <cstdint>

namespace Candle {

	using AssetID = uint64_t;

	static constexpr AssetID kInvalidAssetID = 0;

	template<IsAsset T>
	struct AssetHandle
	{
		AssetID ID = kInvalidAssetID;
	};

}