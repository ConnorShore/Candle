#include "cdlpch.h"
#include "AssetRegistry.h"
#include "AssetRegistrySerializer.h"

#include "Candle/Platform/Platform.h"

namespace Candle {

	void AssetRegistry::AddEntry(AssetRegistryEntry&& entry)
	{
		m_Entries[entry.ID] = std::move(entry);
	}

	void AssetRegistry::LoadRegistry(const std::filesystem::path& path)
	{
		auto spec = AssetRegistrySerializer::Deserialize(path);
		if (!spec)
		{
			CDL_CORE_ERROR(LogChannel::Asset, "Failed to load asset registry from '{}': {}", path.string(), spec.error());
			return;
		}

		Initialize(*spec);
	}

	void AssetRegistry::WriteRegistry(const std::filesystem::path& path)
	{
		auto result = AssetRegistrySerializer::Serialize(path, GetSpec());
		if (!result)
			CDL_CORE_ERROR(LogChannel::Asset, "Failed to write asset registry to '{}': {}", path.string(), result.error());

		CDL_CORE_INFO(LogChannel::Asset, "Wrote asset registry to '{}'", path.string());
	}

	std::optional<AssetRegistryEntry> AssetRegistry::GetEntry(AssetID id) const
	{
		auto it = m_Entries.find(id);
		if (it != m_Entries.end())
			return it->second;

		return std::nullopt;
	}

	void AssetRegistry::Initialize(const AssetRegistrySpec& spec)
	{
		m_Entries = spec.Entries;
		CDL_CORE_INFO(LogChannel::Asset, "Initialized asset registry with {} entries", m_Entries.size());
	}

}