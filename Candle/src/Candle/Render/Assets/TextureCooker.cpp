#include "cdlpch.h"
#include "TextureCooker.h"

#include <ktx.h>
#include <vulkan/vulkan.hpp>

namespace Candle {

	std::expected<std::vector<std::byte>, ImportError> TextureCooker::Cook(const DecodedTexture& decoded, const TextureProperties& properties)
	{
		ktxTexture2* texture;
		ktxTextureCreateInfo createInfo = {
			.vkFormat = properties.ColorSpace == TextureColorSpace::Srgb ? static_cast<ktx_uint32_t>(VK_FORMAT_R8G8B8A8_SRGB) : static_cast<ktx_uint32_t>(VK_FORMAT_R8G8B8A8_UNORM),
			.baseWidth = decoded.Extent.x,
			.baseHeight = decoded.Extent.y,
			.baseDepth = 1,
			.numDimensions = 2,	// TODO: Handle 3D textures if needed
			.numLevels = static_cast<ktx_uint32_t>(decoded.Mips.size()),
			.numLayers = 1,
			.numFaces = 1,
			.isArray = KTX_FALSE,
			.generateMipmaps = decoded.Mips.size() > 1 ? KTX_FALSE : KTX_TRUE,	// If we have multiple mips, we assume they are already provided; otherwise, we can generate them
		};

		KTX_error_code result = ktxTexture2_Create(&createInfo, KTX_TEXTURE_CREATE_ALLOC_STORAGE, &texture);
		if (result != KTX_SUCCESS)
			return std::unexpected(ImportError{ ImportErrorCode::ImportFailed, "Failed to create KTX texture. Error code: " + std::to_string(result) });

		// Set image data
		for (uint32_t mipLevel = 0; mipLevel < decoded.Mips.size(); ++mipLevel)
		{
			const ktx_uint8_t* mipData = reinterpret_cast<const ktx_uint8_t*>(decoded.Mips[mipLevel].data());
			ktx_size_t imageSize = static_cast<ktx_size_t>(decoded.Mips[mipLevel].size());
			KTX_error_code result = ktxTexture_SetImageFromMemory(ktxTexture(texture), mipLevel, 0, 0, mipData, imageSize);
			if (result != KTX_SUCCESS)
			{
				ktxTexture_Destroy(ktxTexture(texture));
				return std::unexpected(ImportError{ ImportErrorCode::ImportFailed, "Failed to set image data for KTX texture. Error code: " + std::to_string(result) });
			}
		}

		// Write the KTX texture to memory (// TODO: Support writing multiple mip levels and array layers if needed)
		ktx_size_t ktxSize = 0;
		ktx_uint8_t* imageData = nullptr;
		result = ktxTexture_WriteToMemory(ktxTexture(texture), &imageData, &ktxSize);
		if (result != KTX_SUCCESS)
		{
			ktxTexture_Destroy(ktxTexture(texture));
			return std::unexpected(ImportError{ ImportErrorCode::ImportFailed, "Failed to write KTX texture to memory. Error code: " + std::to_string(result) });
		}

		const auto* bytes = reinterpret_cast<const std::byte*>(imageData);
		std::vector<std::byte> outputData(bytes, bytes + ktxSize);

		free(imageData);	// libktx allocates it with malloc
		ktxTexture_Destroy(ktxTexture(texture));

		return outputData;
	}

}
