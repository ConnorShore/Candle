#pragma once

#include "TextureData.h"

#include "Candle/Asset/AssetProperties.h"

namespace Candle {

	struct TextureProperties : AssetProperties
	{
		TextureUsage Usage{ TextureUsage::Color };
		TextureColorSpace ColorSpace{ TextureColorSpace::Srgb };
		bool GenerateMips{ true };

		void Read(ryml::ConstNodeRef node) override;
		void Write(ryml::NodeRef node) const override;
	};

}