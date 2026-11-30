#include "cdlpch.h"
#include "TextureProperties.h"

#include <ryml.hpp>

namespace Candle {

	namespace {

		uint32_t NodeToEnum(ryml::ConstNodeRef node, const char* key)
		{
			uint32_t value = 0;
			node[key] >> value;
			return value;
		}

	}

	void TextureProperties::Read(ryml::ConstNodeRef node)
	{
		node["Usage"] >> reinterpret_cast<uint32_t&>(Usage);
		node["ColorSpace"] >> reinterpret_cast<uint32_t&>(ColorSpace);
		node["GenerateMips"] >> GenerateMips;
	}

	void TextureProperties::Write(ryml::NodeRef node) const
	{
		node["Usage"] << static_cast<uint32_t>(Usage);
		node["ColorSpace"] << static_cast<uint32_t>(ColorSpace);
		node["GenerateMips"] << GenerateMips;
	}

}