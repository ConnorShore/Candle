#include "cdlpch.h"
#include "AssetRegistrySerializer.h"

#include <ryml.hpp>

namespace Candle {

	namespace {

		void SerializeEntry(ryml::NodeRef& assetsNode, const AssetRegistryEntry& entry)
		{
			ryml::NodeRef entryNode = assetsNode.append_child();
			entryNode |= ryml::MAP;
			entryNode["ID"] << entry.ID;
			entryNode["Type"] << static_cast<int>(entry.Type);
			entryNode["Name"] << entry.Name;
			entryNode["AssetPath"] << entry.AssetPath.string();
			entryNode["SourcePath"] << entry.SourcePath.string();
			entryNode["SubPath"] << entry.SubPath;
			entryNode["Flags"] << static_cast<int>(entry.Flags);
		}

		AssetRegistryEntry DeserializeEntry(const ryml::ConstNodeRef& entryNode)
		{
			return {
				.ID{ DeserializeFromNode<AssetID>(entryNode["ID"]) },
				.Type{ static_cast<AssetType>(DeserializeFromNode<int>(entryNode["Type"])) },
				.Name{ DeserializeFromNode<std::string>(entryNode["Name"]) },
				.AssetPath{ std::filesystem::path(DeserializeFromNode<std::string>(entryNode["AssetPath"])).make_preferred() },
				.SourcePath{ std::filesystem::path(DeserializeFromNode<std::string>(entryNode["SourcePath"])).make_preferred() },
				.SubPath{ DeserializeFromNode<std::string>(entryNode["SubPath"]) },
				.Flags{ static_cast<AssetEntryFlags>(DeserializeFromNode<int>(entryNode["Flags"])) }
			};
		}

	}

	void AssetRegistrySerializer::Write(ryml::NodeRef root, const AssetRegistrySpec& registrySpec)
	{
		ryml::NodeRef assetsNode = root["Assets"];
		assetsNode |= ryml::SEQ;
		for (const auto& [id, entry] : registrySpec.Entries)
		{
			SerializeEntry(assetsNode, entry);
		}
	}

	void AssetRegistrySerializer::Read(ryml::ConstNodeRef root, AssetRegistrySpec& registrySpec)
	{
		ryml::ConstNodeRef assetsNode = root["Assets"];
		for (const auto& entryNode : assetsNode.children())
		{
			AssetRegistryEntry entry = DeserializeEntry(entryNode);
			registrySpec.Entries.emplace(entry.ID, std::move(entry));
		}
	}

}