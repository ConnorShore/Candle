#pragma once

#include "TextureData.h"
#include "TextureProperties.h"
#include "Candle/Asset/Asset.h"
#include "Candle/Render/Resources/GPUHandles.h"

#include <glm/glm.hpp>

namespace Candle {

	// Threading: main thread only; TextureHandler fills in its data and GPU handle when the AssetManager loads it
	class Texture : public Asset
	{
	public:
		Texture() = default;
		virtual ~Texture() = default;

		inline static constexpr AssetType kType = AssetType::Texture;
		using Properties = TextureProperties;

		inline AssetType GetType() const override { return kType; }

		inline const TextureData& GetTextureData() const { return m_TextureData; }
		inline const GPUTextureHandle& GetGPUHandle() const { return m_GPUHandle; }

	private:
		friend class TextureHandler;

		// TODO: See if these are still relevant after refactor
		TextureData m_TextureData;
		GPUTextureHandle m_GPUHandle;
	};

}