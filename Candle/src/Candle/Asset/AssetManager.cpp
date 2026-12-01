#include "cdlpch.h"
#include "AssetManager.h"
#include "AssetSerializer.h"
#include "AssetRegistry.h"

#include "Candle/Platform/Platform.h"
#include "Candle/Utils/GUIDGenerator.h"

namespace Candle {

	namespace {

		constexpr std::string_view kAssetRegistryFileName = "asset_registry.yaml";
		constexpr std::string_view kAssetFileExtension = ".casset";

		std::string GetTrueFileName(const std::filesystem::path& sourcePath, const std::string& subPath)
		{
			return subPath.empty() ? sourcePath.filename().string() : std::filesystem::path(subPath).filename().string();
		}

		std::string ToAssetFileName(AssetType type, std::string_view subPath)
		{
			std::string nameNoExt = std::filesystem::path(subPath).stem().string();
			return std::format("{}{}", nameNoExt, AssetTypeToExt(type));
		}

		std::string ToAssetFilePath(const std::filesystem::path& destFolder, AssetType type, std::string_view subPath)
		{
			return (destFolder / ToAssetFileName(type, subPath)).string();
		}

	}

	AssetManager::AssetManager(const AssetManagerSpecification& spec)
		: m_Specification(spec), m_Registry(ScopedPtr<AssetRegistry>::Create())
	{
		auto registryFilePath = m_Specification.AssetDirectory / kAssetRegistryFileName;
		if (Platform::FileExists(registryFilePath))
			m_Registry->LoadRegistry(registryFilePath);
	}

	AssetManager::~AssetManager()
	{
		m_Registry->WriteRegistry(m_Specification.AssetDirectory / kAssetRegistryFileName);
	}

	std::expected<std::vector<AssetID>, ImportError> AssetManager::Import(const std::filesystem::path& source, const std::filesystem::path& destFolder)
	{
		auto sourceFile = Platform::ReadFile(source);
		if (!sourceFile)
			return std::unexpected(ImportError{ ImportErrorCode::InvalidSourcePath, std::format("Failed to read source file '{}'", source.string()) });

		IAssetImporter* importer = FindImporter(source.extension().string());
		if (!importer)
			return std::unexpected(ImportError{ ImportErrorCode::NoImporterFound, std::format("No importer found for source file '{}'", source.string()) });

		SourceFile sourceFileData{ source, *sourceFile };
		auto discoveredAssets = importer->Discover(sourceFileData);
		if (!discoveredAssets)
			return std::unexpected(discoveredAssets.error());

		// TODO NOW: Split up portions into methods
		std::vector<AssetID> importedAssetIDs;
		importedAssetIDs.reserve(discoveredAssets->size());
		for (const auto& assetDesc : *discoveredAssets)
		{
			AssetID id = GUIDGenerator::Generate();

			// Write the asset file to the destination folder
			std::string assetFilePath = ToAssetFilePath(destFolder, assetDesc.Type, GetTrueFileName(source, assetDesc.SubPath));
			AssetHeader header{ 
				.ID{ id },
				.Type{ assetDesc.Type }, 
				.Version{ importer->GetVersion() }
			};
			AssetSource assetSource{
				.Path{ source },
				.SubPath{ assetDesc.SubPath },
				.Hash{ 0 }	// TODO NOW: Calculate hash of source file for change detection
			};
			AssetFile assetFile{
				.Header{ header },
				.Source{ assetSource },
				.Properties{ assetDesc.DefaultProperties.Get() }
			};
			auto writeResult = AssetSerializer::Serialize(assetFilePath, assetFile);
			if (!writeResult)
				return std::unexpected(ImportError{ ImportErrorCode::InvalidDestinationPath, std::format("Failed to write asset file '{}'", assetFilePath) });

			auto cookedBytes = importer->Cook(sourceFileData, assetDesc.SubPath, *assetDesc.DefaultProperties);
			if (!cookedBytes)
				return std::unexpected(cookedBytes.error());

			// TODO NOW: Get root path from project settings and add cache folder as a constexpr here (or in project settings)
			auto cookedDataPath = std::format("{}/{}.bin", destFolder.string(), id);
			auto writeCookedResult = Platform::WriteFile(cookedDataPath, *cookedBytes);
			if (!writeCookedResult)
				return std::unexpected(ImportError{ ImportErrorCode::InvalidDestinationPath, std::format("Failed to write cooked data for asset of type {} from source file '{}' to '{}'", static_cast<int>(assetDesc.Type), source.string(), cookedDataPath) });

			// TODO NOW: Add the asset to the registry
			AssetRegistryEntry entry{
				.ID{ id },
				.Type{ assetDesc.Type },
				.Name{ GetTrueFileName(source, assetDesc.SubPath) },
				.AssetPath{ std::filesystem::path(assetFilePath).make_preferred().string()},
				.SourcePath{ std::filesystem::path(source).make_preferred().string() },
				.SubPath{ assetDesc.SubPath },
				.Flags{ AssetEntryFlags::Transient }
			};
			m_Registry->AddEntry(std::move(entry));

			// TODO NOW: Call IAssetLoader to load the asset into memory and add its handle to the asset manager's loaded assets map and add it to return vector

			importedAssetIDs.push_back(id);
		}

		return importedAssetIDs;
	}

	//std::expected<void, ImportError> AssetManager::Reimport(AssetID id)
	//{

	//}

	//std::expected<std::vector<AssetID>, ImportError> AssetManager::FindOrImport(const std::filesystem::path& source, const std::filesystem::path& destFolder)
	//{

	//}

	void AssetManager::RegisterLoader(ScopedPtr<IAssetLoader> loader)
	{
		m_AssetLoaders.push_back(std::move(loader));
	}

	void AssetManager::RegisterImporter(ScopedPtr<IAssetImporter> importer)
	{
		m_AssetImporters.push_back(std::move(importer));
	}

	IAssetImporter* AssetManager::FindImporter(std::string_view extension) const
	{
		for (const auto& importer : m_AssetImporters)
		{
			for (const auto& supportedExtension : importer->GetSupportedExtensions())
			{
				if (supportedExtension == extension)
					return importer.Get();
			}
		}
		return nullptr;
	}

	IAssetLoader* AssetManager::FindLoader(AssetType type) const
	{
		for (const auto& loader : m_AssetLoaders)
		{
			if (loader->GetAssetType() == type)
				return loader.Get();
		}
		return nullptr;
	}

	//uint64_t AssetManager::LoadAsset(SharedPtr<Asset> asset)
	//{
	//	AssetType type = asset->GetType();
	//	std::string name = asset->GetName();
	//	uint64_t uuid = HashToUUID(name, type);

	//	// If there is an existing asset, unload it and replace it with new asset
	//	if (m_Assets.find(uuid) != m_Assets.end())
	//	{
	//		CDL_CORE_WARN(LogChannel::Asset, "Asset {} of type {} is already loaded. Unloading existing asset and replacing with new asset", name, static_cast<int>(type));
	//		UnloadAsset(name, type);
	//	}

	//	m_Assets[uuid] = std::move(asset);

	//	SharedPtr<Asset> savedAsset = m_Assets[uuid];

	//	// Call the appropriate asset handler for the asset type
	//	if (m_AssetHandlers.find(type) != m_AssetHandlers.end())
	//		m_AssetHandlers[type]->OnLoad(*savedAsset);
	//	else
	//		CDL_CORE_WARN(LogChannel::Asset, "No asset handler registered for asset type: {}", static_cast<int>(type));

	//	return uuid;
	//}

	//void AssetManager::UnloadAsset(const std::string& name, AssetType type)
	//{
	//	uint64_t uuid = HashToUUID(name, type);

	//	auto assetIt = m_Assets.find(uuid);
	//	if (assetIt == m_Assets.end())
	//	{
	//		CDL_CORE_WARN(LogChannel::Asset, "No loaded asset named {} to unload", name);
	//		return;
	//	}

	//	if (m_AssetHandlers.find(type) != m_AssetHandlers.end())
	//		m_AssetHandlers[type]->OnUnload(*assetIt->second);
	//	else
	//		CDL_CORE_WARN(LogChannel::Asset, "No asset handler registered for asset type: {}", static_cast<int>(type));

	//	m_Assets.erase(assetIt);
	//}

	//void AssetManager::RegisterAssetHandler(ScopedPtr<IAssetHandler> handler)
	//{
	//	m_AssetHandlers[handler->GetAssetType()] = std::move(handler);
	//}

	//uint64_t AssetManager::HashToUUID(std::string_view name, AssetType type) const
	//{
	//	std::string hashInput = std::string(name) + std::to_string(static_cast<int>(type));
	//	return HashStringToUUID(hashInput);
	//}

	//SharedPtr<Asset> AssetManager::GetAsset(uint64_t uuid) const
	//{
	//	if (m_Assets.find(uuid) != m_Assets.end())
	//		return m_Assets.at(uuid);
	//	else
	//		return nullptr;
	//}

}