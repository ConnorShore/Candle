#pragma once

#include "AssetID.h"
#include "AssetProperties.h"

#include "Candle/Core/Memory/ScopedPtr.h"

#include <expected>
#include <span>
#include <cstdlib>
#include <string>
#include <string_view>

namespace Candle {

	// Each asset type will have its own data structure for the loaded asset, this is the base struct
	struct LoadedAsset
	{
		AssetID ID;
		AssetType Type;

		virtual ~LoadedAsset() = default;
	};

	enum class AssetLoadErrorCode
	{
		AssetNotFound,
		TypeMismatch,
		NoLoaderFound,
		ReadFailed,
		InvalidCookedData,
		InvalidProperties,
	};

	struct AssetLoadError
	{
		AssetLoadErrorCode Code;
		std::string Message;
	};

	class IAssetLoader
	{
	public:
		virtual ~IAssetLoader() = default;

		virtual AssetType GetAssetType() const = 0;

		// Threading: any thread; an empty set for the asset file's properties to be read into
		virtual ScopedPtr<AssetProperties> CreateProperties() const = 0;

		// Threading: job worker; must not touch pools, the registry or other assets
		virtual std::expected<ScopedPtr<LoadedAsset>, AssetLoadError> Load(AssetID id, std::span<const std::byte> cookedBytes) = 0;

		// Threading: main thread; creates the pool slots and the runtime object
		virtual std::expected<ScopedPtr<Asset>, AssetLoadError> Create(LoadedAsset* loaded, AssetProperties* properties, std::string_view debugName) = 0;

		// Threading: main thread; releases what Create created
		virtual void Unload(Asset& asset) = 0;
	};

}