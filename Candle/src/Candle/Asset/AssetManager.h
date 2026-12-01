#pragma once

#include "Asset.h"
#include "AssetID.h"
#include "AssetFile.h"
#include "IAssetImporter.h"
#include "IAssetLoader.h"
#include "ImportError.h"

#include "Candle/Core/Job/JobSystem.h"
#include "Candle/Core/Memory/ScopedPtr.h"

#include <string>
#include <string_view>
#include <filesystem>
#include <unordered_map>
#include <vector>
#include <cstdint>
#include <cstddef>

namespace Candle {

	class AssetRegistry;

	struct AssetManagerSpecification
	{
		std::filesystem::path AssetDirectory;
		Candle::JobSystem& JobSystem;
	};

	class AssetManager
	{
	public:
		AssetManager(const AssetManagerSpecification& spec);
		~AssetManager();

		template<IsAsset T> AssetHandle<T> 
		Load(AssetHandle<T> handle);					// Acquires; returns at once

		template<IsAsset T> AssetHandle<T> 
		Load(const std::filesystem::path& assetPath);	// The asset file's path, never the source's

		void RegisterLoader(ScopedPtr<IAssetLoader> loader);

#if !defined(CDL_DIST)
		// TODO: Eventually return which assets were successfully imported and which failed, with error messages for each failure
		std::expected<std::vector<AssetID>, ImportError> Import(const std::filesystem::path& source, const std::filesystem::path& destFolder);
		//std::expected<void, ImportError> Reimport(AssetID id);
		//std::expected<std::vector<AssetID>, ImportError> FindOrImport(const std::filesystem::path& source, const std::filesystem::path& destFolder);

		void RegisterImporter(ScopedPtr<IAssetImporter> importer);
#endif

	private:
		IAssetImporter* FindImporter(std::string_view extension) const;
		IAssetLoader* FindLoader(AssetType type) const;

	private:
		AssetManagerSpecification m_Specification;
		JobSystem& m_JobSystem;

		ScopedPtr<AssetRegistry> m_Registry;

		std::vector<ScopedPtr<IAssetImporter>> m_AssetImporters;
		std::vector<ScopedPtr<IAssetLoader>> m_AssetLoaders;
		std::vector<ScopedPtr<Asset>> m_LoadedAssets;
	};

	// Temporary placeholder for loose structure
	//class AssetManager
	//{
	//public:
	//	AssetManager() = default;
	//	~AssetManager() = default;

	//	// Temporary placeholder for now (creates default mesh for now)
	//	uint64_t LoadAsset(SharedPtr<Asset> asset);

	//	template<IsAsset T>
	//	[[nodiscard]] inline uint64_t LoadAsset(const std::string& name, const std::filesystem::path& filePath)
	//	{
	//		SharedPtr<T> newAsset = SharedPtr<T>::Create(name, filePath);
	//		return LoadAsset(newAsset);
	//	}

	//	void UnloadAsset(const std::string& name, AssetType type);

	//	// See if can enfore kType to be defined via Asset (IsAsset above should work partially but want compiler error if kType is not defined when creating a new asset class
	//	// Then GetType() can exist in base asset class and return kType (which is static) for the derived class
	//	template<IsAsset T>
	//	[[nodiscard]] inline SharedPtr<T> GetAsset(const std::string& name) const
	//	{
	//		SharedPtr<Asset> asset = GetAsset(HashToUUID(name, T::kType));
	//		CDL_CORE_ASSERT(!asset || asset->GetType() == T::kType, "AssetID collision");
	//		return StaticPointerCast<T>(asset);
	//	}

	//	[[nodiscard]] SharedPtr<Asset> GetAsset(uint64_t uuid) const;

	//	template<IsAsset T>
	//	[[nodiscard]] inline SharedPtr<T> GetAsset(uint64_t uuid) const
	//	{
	//		SharedPtr<Asset> asset = GetAsset(uuid);
	//		CDL_CORE_ASSERT(!asset || asset->GetType() == T::kType, "AssetID collision");
	//		return StaticPointerCast<T>(asset);
	//	}

	//	void RegisterAssetHandler(ScopedPtr<IAssetHandler> handler);

	//private:
	//	// TODO: Probably move to some utility class for hashing
	//	uint64_t HashToUUID(std::string_view name, AssetType type) const;

	//private:
	//	std::unordered_map<uint64_t, SharedPtr<Asset>> m_Assets;
	//	std::unordered_map<AssetType, ScopedPtr<IAssetHandler>> m_AssetHandlers;
	//};

}