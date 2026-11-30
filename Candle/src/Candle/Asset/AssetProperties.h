#pragma once

#include "Asset.h"

#include <ryml.hpp>

#include <concepts>

namespace Candle {

	struct AssetProperties
	{
		virtual ~AssetProperties() = default;

		virtual void Read(ryml::ConstNodeRef node) = 0;
		virtual void Write(ryml::NodeRef node) const = 0;
	};

	template<typename T>
	concept IsCookableAsset = IsAsset<T>
		&& std::derived_from<typename T::Properties, AssetProperties>
		&& std::default_initializable<typename T::Properties>;

}