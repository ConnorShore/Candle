#pragma once

#include "TextureCooker.h"
#include "Candle/Asset/IAssetImporter.h"

namespace Candle {

	// png and jpg through stb_image; each holds a single texture, which TextureCooker cooks
	class StbImporter : public IAssetImporter
	{
	public:
		StbImporter() = default;
		virtual ~StbImporter() = default;

		inline uint32_t GetVersion() const override { return 1u; }

		inline std::span<const std::string_view> GetSupportedExtensions() const override
		{
			static constexpr std::string_view supportedExtensions[] = { ".png", ".jpg", ".jpeg" };
			return supportedExtensions;
		}

		std::expected<std::vector<ImportedAssetDesc>, ImportError> Discover(const SourceFile& source) override;
		std::expected<std::vector<std::byte>, ImportError> Cook(const SourceFile& source, std::string_view subPath, const AssetProperties& properties) override;

	private:
		std::expected<DecodedTexture, ImportError> DecodeStb(const SourceFile& source) const;
	};

}
