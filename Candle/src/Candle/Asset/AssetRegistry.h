#pragma once

#include "AssetID.h"

#include <string>
#include <string_view>
#include <filesystem>
#include <unordered_map>
#include <optional>

namespace Candle {

	enum class AssetEntryFlags
	{
		None,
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

	// An index of the asset files on disk, which stay the source of truth. Rebuilt by Scan, never saved.
	// Threading: main thread only. Async loads will look entries up from job workers, which needs a lock or a frozen copy first
	class AssetRegistry
	{
	public:
		void Scan(const std::filesystem::path& directory);	// Replaces every entry with the asset files found under directory
		void AddEntry(AssetRegistryEntry&& entry);

		std::optional<AssetRegistryEntry> GetEntry(AssetID id) const;

		inline const std::unordered_map<AssetID, AssetRegistryEntry>& GetEntries() const { return m_Entries; }

	private:
		std::unordered_map<AssetID, AssetRegistryEntry> m_Entries;
	};

}
