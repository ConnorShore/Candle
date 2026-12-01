#include "cdlpch.h"
#include "AssetSerializer.h"

#include "Candle/Platform/Platform.h"

namespace Candle {

	namespace {

		void SerializeAssetHeader(ryml::NodeRef& node, const AssetHeader& header)
		{
			node["ID"] << header.ID;
			node["Type"] << static_cast<int>(header.Type);
			node["Version"] << header.Version;
		}

		void SerializeAssetSource(ryml::NodeRef& node, const AssetSource& source)
		{
			node["Path"] << std::filesystem::path(source.Path).make_preferred().string();
			node["SubPath"] << source.SubPath;
			node["Hash"] << source.Hash;
		}

		void DeserializeAssetHeader(const ryml::ConstNodeRef& node, AssetHeader& header)
		{
			header.ID = DeserializeFromNode<AssetID>(node["ID"]);
			header.Type = static_cast<AssetType>(DeserializeFromNode<int>(node["Type"]));
			header.Version = DeserializeFromNode<int>(node["Version"]);
		}

		void DeserializeAssetSource(const ryml::ConstNodeRef& node, AssetSource& source)
		{
			source.Path = std::filesystem::path(DeserializeFromNode<std::string>(node["Path"])).make_preferred();
			source.SubPath = DeserializeFromNode<std::string>(node["SubPath"]);
			source.Hash = DeserializeFromNode<uint64_t>(node["Hash"]);
		}

	}

	void AssetSerializer::Write(ryml::NodeRef root, const AssetFile& assetFile)
	{
		ryml::NodeRef assetsNode = root["Header"];
		assetsNode |= ryml::MAP;
		SerializeAssetHeader(assetsNode, assetFile.Header);
		if (assetFile.Source.has_value())
		{
			root["Source"];
			ryml::NodeRef sourceNode = root["Source"];
			sourceNode |= ryml::MAP;
			SerializeAssetSource(sourceNode, assetFile.Source.value());
		}

		root["Properties"];
		ryml::NodeRef propertiesNode = root["Properties"];
		propertiesNode |= ryml::MAP;
		assetFile.Properties->Write(propertiesNode);
	}

	void AssetSerializer::Read(ryml::ConstNodeRef root, AssetFile& assetFile)
	{
		DeserializeAssetHeader(root["Header"], assetFile.Header);
		if (root.has_child("Source"))
			DeserializeAssetSource(root["Source"], assetFile.Source.emplace());

		// Deserialize leaves this null, since the concrete type depends on Header.Type; the registry scan only needs the header
		// and source. TODO: create them from Header.Type once loading reads asset files
		if (assetFile.Properties)
			assetFile.Properties->Read(root["Properties"]);
	}

}