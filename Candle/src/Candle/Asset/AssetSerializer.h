#pragma once

#include "Serializer.h"
#include "AssetFile.h"

#include <expected>
#include <filesystem>
#include <string>

namespace Candle {

	class AssetSerializer : public Serializer<AssetSerializer, AssetFile>
	{
	public:
		static void Write(ryml::NodeRef root, const AssetFile& assetFile);
		static void Read(ryml::ConstNodeRef root, AssetFile& assetFile);
	};

}