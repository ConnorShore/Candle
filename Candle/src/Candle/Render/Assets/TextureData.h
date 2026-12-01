#pragma once

#include "Candle/Render/Vulkan/SamplerType.h"

#include "Candle/Core/Core.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <string_view>

namespace Candle {

	enum class TextureUsage
	{
		Undefined,
		Color,
		NormalMap,
		SpecularMap,
		RoughnessMap,
		MetallicMap,
		RoughnessMetallicMap
	};

	enum class TextureColorSpace : uint8_t
	{
		Undefined,
		Srgb,
		Linear,
	};

	// Only formats every Vulkan device must sample with linear filtering, so RGB data is expanded to RGBA8, as stb does.
	// R8 and RG8 hold data such as masks or normal XY, and their sRGB variants are optional, so they are linear only.
	enum class TextureFormat : uint8_t
	{
		Undefined,
		Rgba8,
		Rg8,
		R8
	};

	// Engine textures TexturePool creates before any other, in this order, so each one's bindless index is its value
	enum class DefaultTexture : uint32_t
	{
		Error,	// What a missing or failed texture resolves to
		Count
	};

	// Texture data is tightly packed: rows of Extent.x texels, with no padding between them
	inline uint32_t BytesPerTexel(TextureFormat format)
	{
		switch (format)
		{
		case TextureFormat::Rgba8: return 4;
		case TextureFormat::Rg8:   return 2;
		case TextureFormat::R8:    return 1;
		}

		CDL_CORE_ASSERT(false, "Unhandled TextureFormat");
		return 0;
	}

	inline TextureUsage GetTextureUsageFromFileName(std::string_view fileName)
	{
		if (fileName.find("normal") != std::string_view::npos || fileName.find("_n") != std::string_view::npos)
			return TextureUsage::NormalMap;
		else if (fileName.find("specular") != std::string_view::npos || fileName.find("_s") != std::string_view::npos)
			return TextureUsage::SpecularMap;
		else if (fileName.find("roughness") != std::string_view::npos || fileName.find("_r") != std::string_view::npos)
			return TextureUsage::RoughnessMap;
		else if (fileName.find("metallic") != std::string_view::npos || fileName.find("_m") != std::string_view::npos)
			return TextureUsage::MetallicMap;
		else if (fileName.find("roughness_metallic") != std::string_view::npos || fileName.find("_rm") != std::string_view::npos)
			return TextureUsage::RoughnessMetallicMap;

		return TextureUsage::Color;
	}

	struct TextureData
	{
		SamplerType Sampler;
		TextureUsage Usage;
		TextureColorSpace ColorSpace;
		TextureFormat Format;
		glm::uvec2 Extent;
	};

}