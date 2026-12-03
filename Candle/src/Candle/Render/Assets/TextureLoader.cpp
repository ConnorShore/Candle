#include "cdlpch.h"
#include "TextureLoader.h"
#include "Texture.h"

#include "Candle/Render/Resources/TexturePool.h"
#include "Candle/Render/Vulkan/VulkanUtils.h"

#include <ktx.h>

namespace Candle {

	namespace {

		TextureFormat GetTextureFormat(ktxTexture* texture) 
		{
			if (texture->classId != ktxTexture2_c) 
			{
				CDL_CORE_ERROR(LogChannel::Render, "ReadRawFormat(): Unsupported KTX texture class ID:", static_cast<uint32_t>(texture->classId));
				return TextureFormat::Undefined;
			}

			auto* tex2 = reinterpret_cast<ktxTexture2*>(texture);
			uint32_t vkFormat = tex2->vkFormat;
			return ToTextureFormat(static_cast<vk::Format>(vkFormat));
		}

		TextureColorSpace GetTextureColorSpace(ktxTexture* texture)
		{
			if (texture->classId != ktxTexture2_c)
			{
				CDL_CORE_ERROR(LogChannel::Render, "GetTextureColorSpace(): Unsupported KTX texture class ID:", static_cast<uint32_t>(texture->classId));
				return TextureColorSpace::Undefined;
			}

			auto* tex2 = reinterpret_cast<ktxTexture2*>(texture);
			khr_df_transfer_e transfer = ktxTexture2_GetTransferFunction_e(tex2);

			if (transfer == KHR_DF_TRANSFER_SRGB) {
				return TextureColorSpace::Srgb;
			}
			if (transfer == KHR_DF_TRANSFER_LINEAR) {
				return TextureColorSpace::Linear;
			}

			return TextureColorSpace::Undefined;
		}

	}

	TextureLoader::TextureLoader(TexturePool& texturePool)
		: m_TexturePool(texturePool)
	{
	}

	std::expected<ScopedPtr<LoadedAsset>, AssetLoadError> TextureLoader::Load(AssetID id, std::span<const std::byte> cookedBytes)
	{
		CDL_PROFILE_SCOPE("TextureLoader::Load");
		CDL_PROFILE_SCOPE_METADATA(cookedBytes.size());

		ktxTexture* rawTexture = nullptr;

		KTX_error_code result = ktxTexture_CreateFromMemory(
			reinterpret_cast<const ktx_uint8_t*>(cookedBytes.data()),
			cookedBytes.size(),
			KTX_TEXTURE_CREATE_LOAD_IMAGE_DATA_BIT,
			&rawTexture
		);

		if (result != KTX_SUCCESS || !rawTexture)
			return std::unexpected(AssetLoadError{ AssetLoadErrorCode::InvalidCookedData, std::format("Failed to load cooked texture '{}'", id) });

		ktx_size_t imageSize = ktxTexture_GetImageSize(rawTexture, 0);
		ktx_size_t offset = 0;
		ktxTexture_GetImageOffset(rawTexture, 0, 0, 0, &offset);

		const auto* src = reinterpret_cast<const std::byte*>(ktxTexture_GetData(rawTexture) + offset);
		std::vector<std::byte> textureData(src, src + imageSize);

		auto texAssetData = ScopedPtr<TextureLoadedAsset>::Create();
		texAssetData->ID = id;
		texAssetData->Type = AssetType::Texture;
		texAssetData->Extent = glm::uvec2(rawTexture->baseWidth, rawTexture->baseHeight);
		texAssetData->Format = GetTextureFormat(rawTexture);
		texAssetData->ColorSpace = GetTextureColorSpace(rawTexture);
		texAssetData->Data = std::move(textureData);

		ktxTexture_Destroy(rawTexture);

		return texAssetData;
	}

	ScopedPtr<AssetProperties> TextureLoader::CreateProperties() const
	{
		return ScopedPtr<TextureProperties>::Create();
	}

	std::expected<ScopedPtr<Asset>, AssetLoadError> TextureLoader::Create(LoadedAsset* loaded, AssetProperties* properties, std::string_view debugName)
	{
		CDL_PROFILE_SCOPE("TextureLoader::Create");

		TextureProperties* textureProperties = dynamic_cast<TextureProperties*>(properties);
		if (!textureProperties)
			return std::unexpected(AssetLoadError{ AssetLoadErrorCode::InvalidProperties, std::format("Failed to create texture '{}': invalid properties", loaded->ID) });

		TextureLoadedAsset* textureLoadedAsset = dynamic_cast<TextureLoadedAsset*>(loaded);

		TextureData texData{
			.Sampler = SamplerType::LinearWrap,	// TODO: Figure out where to set this (should it come from TextureProperties?)
			.Usage = textureProperties->Usage,
			.ColorSpace = textureLoadedAsset->ColorSpace,
			.Format = textureLoadedAsset->Format,
			.Extent = textureLoadedAsset->Extent
		};

		TextureCreateSpec spec{
			.Data = textureLoadedAsset->Data,
			.Extent = textureLoadedAsset->Extent,
			.Format = textureLoadedAsset->Format,
			.ColorSpace = textureLoadedAsset->ColorSpace,
			.DebugName = std::string(debugName)
		};

		ScopedPtr<Texture> textureAsset = ScopedPtr<Texture>::Create();
		textureAsset->m_TextureData = std::move(texData);
		textureAsset->m_GPUHandle = m_TexturePool.CreateTexture(std::move(spec));
		return textureAsset;
	}

	void TextureLoader::Unload(Asset& asset)
	{
		Texture& textureAsset = static_cast<Texture&>(asset);

		if (textureAsset.m_GPUHandle.IsValid())
			m_TexturePool.ReleaseTexture(textureAsset.m_GPUHandle);

		textureAsset.m_GPUHandle = GPUTextureHandle{}; // Reset the handle to an invalid state
	}

}