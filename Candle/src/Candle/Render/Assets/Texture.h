#pragma once

#include "TextureData.h"
#include "TextureProperties.h"
#include "TextureLoader.h"

#include "Candle/Asset/Asset.h"
#include "Candle/Render/Resources/GPUHandles.h"

namespace Candle {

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
		friend TextureLoader;

		TextureData m_TextureData;
		GPUTextureHandle m_GPUHandle;
	};

}