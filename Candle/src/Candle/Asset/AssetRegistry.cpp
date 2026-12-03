#include "cdlpch.h"
#include "AssetRegistry.h"
#include "AssetSerializer.h"

#include "Candle/Platform/Platform.h"
#include "Candle/Utils/Hash.h"

namespace Candle {

	namespace {

		uint64_t CreateEntryHash(std::filesystem::path sourcePath, std::string_view subPath)
		{
			std::string normalized = sourcePath.lexically_normal().generic_string();
			std::string combined = normalized + "|" + std::string(subPath);
			return Hash::HH3_Hash64(combined.c_str(), combined.size());
		}
	}

	void AssetRegistry::Scan(const std::filesystem::path& directory)
	{
		m_Entries.clear();

		auto files = Platform::ListFilesRecursive(directory);
		if (!files)
		{
			if (files.error().Code == FileErrorCode::NotFound)
				CDL_CORE_WARN(LogChannel::Asset, "Asset directory '{}' doesn't exist", directory.string());
			else
				CDL_CORE_ERROR(LogChannel::Asset, "Failed to scan '{}' for asset files: {} (OS error {})", directory.string(), ToString(files.error().Code), files.error().OSError);
			return;
		}

		for (const auto& path : *files)
		{
			if (path.extension() != kAssetFileExtension)
				continue;

			auto assetFile = AssetSerializer::Deserialize(path);
			if (!assetFile)
			{
				CDL_CORE_ERROR(LogChannel::Asset, "Skipping asset file '{}': {}", path.string(), assetFile.error());
				continue;
			}

			AssetRegistryEntry entry{
				.ID{ assetFile->Header.ID },
				.Type{ assetFile->Header.Type },
				.Name{ AssetNameFromFile(path) },
				.AssetPath{ path },
				.Flags{ AssetEntryFlags::None }
			};
			if (assetFile->Source)
			{
				entry.SourcePath = assetFile->Source->Path;
				entry.SubPath = assetFile->Source->SubPath;
				if (!Platform::FileExists(entry.SourcePath))
					entry.Flags = AssetEntryFlags::MissingSource;
			}

			// A copied asset file keeps the original's ID
			auto [it, inserted] = m_Entries.try_emplace(entry.ID, std::move(entry));
			if (!inserted)
			{
				CDL_CORE_WARN(LogChannel::Asset, "Skipping asset file '{}': it has the same ID as '{}'", path.string(), it->second.AssetPath.string());
				continue;
			}

			// Add the hash of the source file path to the hash-to-ID map for quick lookups
			uint64_t hash = CreateEntryHash(it->second.SourcePath.string(), it->second.SubPath);
			m_HashToIDMap[hash] = entry.ID;
		}

		CDL_CORE_INFO(LogChannel::Asset, "Found {} assets under '{}'", m_Entries.size(), directory.string());
	}

	void AssetRegistry::AddEntry(AssetRegistryEntry&& entry)
	{
		// Importing over an existing asset file gives it a new ID, so the entry under the old one is stale
		std::erase_if(m_Entries, [&](const auto& pair) { return pair.second.AssetPath == entry.AssetPath; });
		m_HashToIDMap[CreateEntryHash(entry.SourcePath, entry.SubPath)] = entry.ID;
		m_Entries[entry.ID] = std::move(entry);
	}

	std::optional<AssetRegistryEntry> AssetRegistry::GetEntry(AssetID id) const
	{
		auto it = m_Entries.find(id);
		if (it != m_Entries.end())
			return it->second;

		return std::nullopt;
	}

	std::optional<AssetRegistryEntry> AssetRegistry::GetEntry(std::string_view sourcePath, std::string_view subPath) const
	{
		if (m_HashToIDMap.empty())
			return std::nullopt;

		uint64_t hash = CreateEntryHash(sourcePath, subPath);
		auto it = m_HashToIDMap.find(hash);
		if (it != m_HashToIDMap.end())
			return GetEntry(it->second);

		return std::nullopt;
	}

}
