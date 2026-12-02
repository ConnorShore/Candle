#pragma once

#include "TextureData.h"

#include "Candle/Asset/IAssetLoader.h"

#include <glm/glm.hpp>

namespace Candle {

	class TexturePool;

	struct TextureLoadedAsset : public LoadedAsset
	{
		glm::uvec2 Extent;
		TextureFormat Format;
		TextureColorSpace ColorSpace;
		std::vector<std::byte> Data;
	};
	
	class TextureLoader : public IAssetLoader
	{
	public:
		TextureLoader(TexturePool& texturePool);
		virtual ~TextureLoader() = default;

		virtual ScopedPtr<AssetProperties> CreateProperties() const override;
		virtual std::expected<ScopedPtr<LoadedAsset>, AssetLoadError> Load(AssetID id, std::span<const std::byte> cookedBytes) override;
		virtual std::expected<ScopedPtr<Asset>, AssetLoadError> Create(LoadedAsset* loaded, AssetProperties* properties, std::string_view debugName) override;
		virtual void Unload(Asset& asset) override;

		inline virtual AssetType GetAssetType() const override { return AssetType::Texture; }

	private:
		TexturePool& m_TexturePool;
	};

}