#pragma once

#include "AssetID.h"
#include "Asset.h"
#include "AssetProperties.h"

#include "Candle/Core/Memory/ScopedPtr.h"

#include <filesystem>
#include <expected>
#include <format>
#include <optional>
#include <string>
#include <string_view>

namespace Candle {

	constexpr std::string_view kAssetFileExtension = ".casset";

	inline std::filesystem::path ToAssetFileName(std::string_view name, AssetType type)
	{
		return std::format("{}.{}{}", name, AssetTypeToTag(type), kAssetFileExtension);
	}

	inline std::filesystem::path ToCookedFileName(AssetID id)
	{
		return std::format("{}.bin", id);
	}

	inline std::string AssetNameFromFile(const std::filesystem::path& assetFile)
	{
		return assetFile.stem().stem().string();
	}

	struct AssetHeader
	{
		AssetID ID;
		AssetType Type;
		uint32_t Version;
	};

	struct AssetSource
	{
		std::filesystem::path Path;
		std::string SubPath;
		uint64_t Hash;
	};

	struct AssetFile
	{
		AssetHeader Header;
		std::optional<AssetSource> Source;
		AssetProperties* Properties;
	};

}