#include "cdlpch.h"
#include "StbImporter.h"

#include "TextureProperties.h"

#include <stb_image.h>
#include <format>

namespace Candle {

	std::expected<std::vector<ImportedAssetDesc>, ImportError> StbImporter::Discover(const SourceFile& source)
	{
		// Supported file types only contain a single texture asset,
		// so we can just return a single ImportedAssetDesc for the source file
		TextureUsage usage = GetTextureUsageFromFileName(source.Path.filename().string());
		ScopedPtr<TextureProperties> defaultProperties = ScopedPtr<TextureProperties>::Create();
		defaultProperties->Usage = usage;
		defaultProperties->ColorSpace = usage == TextureUsage::Color ? TextureColorSpace::Srgb : TextureColorSpace::Linear;
		defaultProperties->GenerateMips = true;

		std::vector<ImportedAssetDesc> descs;
		descs.push_back(ImportedAssetDesc{
			.Type = AssetType::Texture,
			.SubPath = "",	// The subpath is empty because the source file itself is the asset
			.DefaultProperties = std::move(defaultProperties)
		});
		return descs;
	}

	std::expected<std::vector<std::byte>, ImportError> StbImporter::Cook(const SourceFile& source, std::string_view subPath, const AssetProperties& properties)
	{
		const auto* textureProperties = dynamic_cast<const TextureProperties*>(&properties);
		if (!textureProperties)
			return std::unexpected(ImportError{ ImportErrorCode::ImportFailed, std::format("'{}' only holds a texture, but its asset file has another type's properties", source.Path.string()) });

		auto decoded = DecodeStb(source);
		if (!decoded)
			return std::unexpected(decoded.error());

		return TextureCooker::Cook(*decoded, *textureProperties);
	}

	std::expected<DecodedTexture, ImportError> StbImporter::DecodeStb(const SourceFile& source) const
	{
		int width = 0, height = 0, fileChannels = 0;
		const stbi_uc* stbData = reinterpret_cast<const stbi_uc*>(source.Bytes.data());
		stbi_uc* pixels = stbi_load_from_memory(stbData, static_cast<int>(source.Bytes.size()), &width, &height, &fileChannels, STBI_rgb_alpha);
		if (!pixels)
			return std::unexpected(ImportError{ ImportErrorCode::ImportFailed, std::format("Failed to decode '{}': {}", source.Path.string(), stbi_failure_reason()) });

		const auto* first = reinterpret_cast<const std::byte*>(pixels);

		DecodedTexture decoded{
			.Format{ TextureFormat::Rgba8 },
			.Extent{ static_cast<uint32_t>(width), static_cast<uint32_t>(height) }
		};
		decoded.Mips.emplace_back(first, first + static_cast<size_t>(width) * height * 4);

		stbi_image_free(pixels);
		return decoded;
	}

}
