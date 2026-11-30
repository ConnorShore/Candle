#include "cdlpch.h"
#include "AssetSerializer.h"

#include "Candle/Platform/Platform.h"

#include <ryml.hpp>
#include <ryml_std.hpp>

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
			node["Path"] << source.Path.string();
			node["SubPath"] << source.SubPath;
			node["Hash"] << source.Hash;
		}

		void DeserializeAssetHeader(const ryml::NodeRef& node, AssetHeader& header)
		{
			node["ID"] >> header.ID;
			int typeInt;
			node["Type"] >> typeInt;
			header.Type = static_cast<AssetType>(typeInt);
			node["Version"] >> header.Version;
		}

		void DeserializeAssetSource(const ryml::NodeRef& node, AssetSource& source)
		{
			std::string pathStr;
			node["Path"] >> pathStr;
			source.Path = std::filesystem::path(pathStr);
			node["SubPath"] >> source.SubPath;
			node["Hash"] >> source.Hash;
		}
	}

	std::expected<void, std::string> AssetSerializer::WriteAssetFile(const std::filesystem::path& path, const AssetFile& assetFile)
	{
		ryml::Tree tree;
		ryml::NodeRef root = tree.rootref();
		root |= ryml::MAP;

		root["Asset"];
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

		// Dry-run with an empty substr to calculate the exact required byte length
		c4::substr out;
		c4::csubstr required = ryml::emit_yaml(tree, out, ryml::EMIT_YAML);
		std::vector<std::byte> buffer(required.len);

		c4::substr view(reinterpret_cast<char*>(buffer.data()), buffer.size());
		ryml::emit_yaml(tree, view);

		auto result = Platform::WriteFile(path, buffer);
		if (!result)
			return std::unexpected("Failed to write asset file to disk: " + result.error().OSError);

		return {};
	}

	std::optional<AssetFile> AssetSerializer::ReadAssetFile(const std::filesystem::path& path)
	{
		auto fileData = Platform::ReadFile(path);
		if (!fileData)
			return std::nullopt;

		ryml::csubstr view(reinterpret_cast<const char*>(fileData->data()), fileData->size());
		ryml::Tree tree = ryml::parse_in_arena(view);
		ryml::NodeRef root = tree.rootref();

		AssetFile assetFile;
		DeserializeAssetHeader(root["Header"], assetFile.Header);
		if (root.has_child("Source"))
			DeserializeAssetSource(root["Source"], assetFile.Source.emplace());
		assetFile.Properties->Read(root["Properties"]);

		return assetFile;
	}

}