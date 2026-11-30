#pragma once

#include "AssetID.h"

#include <expected>
#include <span>
#include <cstdlib>

namespace Candle {

	struct LoadedAsset
	{
		// Each asset type will have its own data structure for the loaded asset, this is the base struct
		AssetID ID;
	};

	enum class AssetLoadError
	{
		InvalidCookedData
	};

	class IAssetLoader
	{
	public:
		virtual ~IAssetLoader() = default;

		virtual AssetType GetAssetType() const = 0;

		virtual std::expected<LoadedAsset, AssetLoadError> LoadAsset(AssetID id, std::span<std::byte> cookedBytes) = 0;
	};

}