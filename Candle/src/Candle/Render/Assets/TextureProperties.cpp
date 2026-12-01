#include "cdlpch.h"
#include "TextureProperties.h"

#include "Candle/Utils/SerializerUtils.h"

#include <ryml.hpp>

namespace Candle {

	void TextureProperties::Read(ryml::ConstNodeRef node)
	{
		Usage = static_cast<TextureUsage>(DeserializeFromNode<uint32_t>(node["Usage"]));
		ColorSpace = static_cast<TextureColorSpace>(DeserializeFromNode<uint32_t>(node["ColorSpace"]));
		GenerateMips = DeserializeFromNode<bool>(node["GenerateMips"]);
	}

	void TextureProperties::Write(ryml::NodeRef node) const
	{
		node["Usage"] << static_cast<uint32_t>(Usage);
		node["ColorSpace"] << static_cast<uint32_t>(ColorSpace);
		node["GenerateMips"] << GenerateMips;
	}

}