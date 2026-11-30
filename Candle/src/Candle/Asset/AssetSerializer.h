#pragma once

#include "AssetFile.h"

#include <expected>
#include <filesystem>
#include <string>

namespace Candle {

	class AssetSerializer
	{
	public:
		static std::expected<void, std::string> WriteAssetFile(const std::filesystem::path& path, const AssetFile& assetFile);
		static std::optional<AssetFile> ReadAssetFile(const std::filesystem::path& path);
	};

}