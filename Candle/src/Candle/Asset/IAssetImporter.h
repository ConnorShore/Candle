#pragma once

#include "AssetID.h"
#include "Asset.h"
#include "AssetProperties.h"
#include "ImportError.h"

#include "Candle/Core/Memory/ScopedPtr.h"

#include <span>
#include <string>
#include <string_view>
#include <filesystem>
#include <expected>
#include <vector>
#include <cstddef>
#include <cstdint>

namespace Candle {

	struct SourceFile
	{
		std::filesystem::path Path;
		std::span<const std::byte> Bytes;
	};

	struct ImportedAssetDesc
	{
		AssetType Type;
		std::string SubPath;
		ScopedPtr<AssetProperties> DefaultProperties;
	};

	// One per source format. Import and cook both go to the importer for the source's extension, and its Cook decodes
	// the one asset it's asked for and hands it to that asset type's cooker.
	class IAssetImporter
	{
	public:
		virtual ~IAssetImporter() = default;
		virtual std::span<const std::string_view> GetSupportedExtensions() const = 0;
		virtual uint32_t GetVersion() const = 0;	// Bump when decoding changes; each cooker versions its own output

		// Every asset the source holds, each with default properties guessed from the file. Reads headers and structure only.
		virtual std::expected<std::vector<ImportedAssetDesc>, ImportError> Discover(const SourceFile& source) = 0;

		// Properties only go in, since the asset file owns them after import. Everything else is read from the source again.
		virtual std::expected<std::vector<std::byte>, ImportError> Cook(const SourceFile& source, std::string_view subPath, const AssetProperties& properties) = 0;
	};

}
