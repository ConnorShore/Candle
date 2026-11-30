#pragma once

#include "TextureData.h"
#include "TextureProperties.h"
#include "Candle/Asset/ImportError.h"

#include <glm/glm.hpp>

#include <vector>
#include <expected>
#include <cstddef>
#include <cstdint>

namespace Candle {

	struct DecodedTexture
	{
		TextureFormat Format{ TextureFormat::Undefined };
		glm::uvec2 Extent{ 0 };
		std::vector<std::vector<std::byte>> Mips;	// Pixels for each mip level, in order, with the first being the full-size image
	};

	// Turns a decoded texture into its cooked KTX2 file, whichever importer decoded it
	class TextureCooker
	{
	public:
		static constexpr uint32_t kVersion = 1u;

		static std::expected<std::vector<std::byte>, ImportError> Cook(const DecodedTexture& decoded, const TextureProperties& properties);
	};

}
