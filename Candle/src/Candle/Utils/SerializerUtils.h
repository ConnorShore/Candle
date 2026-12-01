#pragma once

#include <ryml.hpp>
#include <ryml_std.hpp>

namespace Candle {

	template<typename T>
	inline T DeserializeFromNode(const ryml::ConstNodeRef& node)
	{
		T value;
		node >> value;
		return value;
	}

}