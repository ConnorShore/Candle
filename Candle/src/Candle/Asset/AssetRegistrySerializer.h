#pragma once

#include "Serializer.h"
#include "AssetRegistry.h"

namespace Candle {

	class AssetRegistrySerializer : public Serializer<AssetRegistrySerializer, AssetRegistrySpec>
	{
	public:
		static void Write(ryml::NodeRef root, const AssetRegistrySpec& registrySpec);
		static void Read(ryml::ConstNodeRef root, AssetRegistrySpec& registrySpec);
	};

}