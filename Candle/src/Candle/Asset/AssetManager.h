#pragma once

#include "Asset.h"
#include "AssetID.h"
#include "AssetFile.h"
#include "IAssetImporter.h"
#include "IAssetLoader.h"
#include "ImportError.h"
#include "AssetLoadTable.h"

#include "Candle/Core/Job/JobSystem.h"
#include "Candle/Core/Memory/ScopedPtr.h"

#include <string>
#include <string_view>
#include <filesystem>
#include <unordered_map>
#include <vector>
#include <cstdint>
#include <cstddef>
#include <expected>

namespace Candle {

	class AssetRegistry;

	struct AssetManagerSpecification
	{
		std::filesystem::path AssetDirectory;
		Candle::JobSystem& JobSystem;
	};

	enum class AssetStatus
	{
		Invalid,
		Unloaded,
		Loading,
		Loaded
	};

	class AssetManager
	{
	public:
		AssetManager(const AssetManagerSpecification& spec);
		~AssetManager();

		void Update();	// Main thread; flushes creation queue and adds created assets to m_LoadedAssets

		template<IsAsset T>
		std::expected<T*, AssetLoadError> Load(AssetHandle<T> handle);		// Main thread; blocks until created, or returns it if it already is

		template<IsAsset T>
		void LoadAsync(AssetHandle<T> handle);

		template<IsAsset T>
		T* Get(AssetHandle<T> handle) const;	// Returns nullptr if not loaded

		template<IsAsset T>
		AssetStatus GetStatus(AssetHandle<T> handle);

		void RegisterLoader(ScopedPtr<IAssetLoader> loader);

#if !defined(CDL_DIST)
		// TODO: Eventually return which assets were successfully imported and which failed, with error messages for each failure
		std::expected<std::vector<AssetID>, ImportError> Import(const std::filesystem::path& source, const std::filesystem::path& destFolder);
		std::expected<std::vector<AssetID>, ImportError> FindOrImport(const std::filesystem::path& source, const std::filesystem::path& destFolder);
		std::expected<void, ImportError> Reimport(AssetID id);

		void RegisterImporter(ScopedPtr<IAssetImporter> importer);
#endif

	private:
		struct DiscoverAssetsResult
		{
			IAssetImporter* Importer;
			std::vector<ImportedAssetDesc> Descs;
			const SourceFile& Source;
		};

		std::expected<DiscoverAssetsResult, ImportError> DiscoverAssets(const SourceFile& sourceFile, const std::filesystem::path& destFolder);
		std::expected<std::vector<AssetID>, ImportError> ImportAssets(const DiscoverAssetsResult& discoveredAssets, const std::filesystem::path& destFolder);

		std::expected<Asset*, AssetLoadError> LoadAsset(AssetID id, AssetType type);
		void LoadAssetAsync(AssetID id, AssetType type);

		IAssetImporter* FindImporter(std::string_view extension) const;
		IAssetLoader* FindLoader(AssetType type) const;

	private:
		AssetManagerSpecification m_Specification;
		JobSystem& m_JobSystem;

		ScopedPtr<AssetRegistry> m_Registry;
		AssetLoadTable m_LoadTable;

		std::vector<ScopedPtr<IAssetImporter>> m_AssetImporters;
		std::vector<ScopedPtr<IAssetLoader>> m_AssetLoaders;
		std::unordered_map<AssetID, ScopedPtr<Asset>> m_LoadedAssets;
	};

	// TODO NOW: Add these to a .inl file
	template<IsAsset T>
	AssetStatus Candle::AssetManager::GetStatus(AssetHandle<T> handle)
	{
		if (m_LoadedAssets.find(handle.ID) != m_LoadedAssets.end())
			return AssetStatus::Loaded;
		else if (m_LoadTable.IsAssetLoading(handle.ID))
			return AssetStatus::Loading;
		else if (m_Registry->GetEntry(handle.ID))
			return AssetStatus::Unloaded;
		else
			return AssetStatus::Invalid;
	}

	template<IsAsset T>
	T* Candle::AssetManager::Get(AssetHandle<T> handle) const
	{
		auto it = m_LoadedAssets.find(handle.ID);
		if (it == m_LoadedAssets.end())
			return nullptr;

		CDL_CORE_ASSERT(it->second->GetType() == T::kType, "Asset {} isn't a {}", handle.ID, AssetTypeToTag(T::kType));
		return static_cast<T*>(it->second.Get());
	}

	template<IsAsset T>
	void Candle::AssetManager::LoadAsync(AssetHandle<T> handle)
	{
		LoadAssetAsync(handle.ID, T::kType);
	}

	template<IsAsset T>
	std::expected<T*, AssetLoadError> Candle::AssetManager::Load(AssetHandle<T> handle)
	{
		auto asset = LoadAsset(handle.ID, T::kType);
		if (!asset)
			return std::unexpected(std::move(asset.error()));

		return static_cast<T*>(*asset);
	}

}