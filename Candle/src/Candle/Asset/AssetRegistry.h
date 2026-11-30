#pragma once

#include "AssetID.h"

#include <string>
#include <filesystem>
#include <unordered_map>
#include <optional>

namespace Candle {

	enum class AssetEntryFlags
	{
		Transient,
		BuiltIn,
		MissingSource,
		OutOfDate
	};

	struct AssetRegistryEntry
	{
		AssetID ID;
		AssetType Type;
		std::string Name;
		std::filesystem::path AssetPath;
		std::filesystem::path SourcePath;
		std::string SubPath;
		AssetEntryFlags Flags;
	};

	class AssetRegistry
	{
	public:
		void AddEntry(AssetRegistryEntry&& entry);

		void LoadRegistry(const std::filesystem::path& path);
		void WriteRegistry(const std::filesystem::path& path);

		std::optional<AssetRegistryEntry> GetEntry(AssetID id) const;

		inline const std::unordered_map<AssetID, AssetRegistryEntry>& GetEntries() const { return m_Entries; }

	private:
		std::unordered_map<AssetID, AssetRegistryEntry> m_Entries;
	};

}