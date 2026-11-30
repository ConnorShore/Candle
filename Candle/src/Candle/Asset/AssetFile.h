#pragma once

#include "AssetID.h"
#include "Asset.h"
#include "AssetProperties.h"

#include "Candle/Core/Memory/ScopedPtr.h"

#include <filesystem>
#include <expected>
#include <optional>

namespace Candle {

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