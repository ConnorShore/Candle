#include "cdlpch.h"
#include "AssetManager.h"
#include "AssetSerializer.h"
#include "AssetRegistry.h"

#include "Candle/Platform/Platform.h"
#include "Candle/Utils/GUIDGenerator.h"

namespace Candle {

	namespace {

		// Only the source file loses its extension; a subpath like "Cube.001" is a name, not a file
		std::string GetAssetName(const std::filesystem::path& source, std::string_view subPath)
		{
			if (subPath.empty())
				return source.stem().string();
			return std::string(subPath.substr(subPath.find_last_of('/') + 1));
		}

		struct ImportJobResult
		{
			AssetID Id;
			std::string Name;
			std::expected<ScopedPtr<LoadedAsset>, ImportError> Loaded;
		};

		struct ImportJobData
		{
			std::span<const ImportedAssetDesc> Descs;
			std::span<IAssetLoader* const> Loaders;
			std::span<ImportJobResult> Results;
			IAssetImporter* Importer;
			const SourceFile& SourceFileData;
			const std::filesystem::path& DestFolder;
		};

		// Threading: job worker; each index writes only its own Results slot, which the main thread reads after WaitForJob
		void ImportAssetJobFunc(uintptr_t data, uint32_t index)
		{
			ImportJobData* jobData = reinterpret_cast<ImportJobData*>(data);
			const ImportedAssetDesc& assetDesc = jobData->Descs[index];
			const SourceFile& sourceFileData = jobData->SourceFileData;

			IAssetLoader* loader = jobData->Loaders[index];
			IAssetImporter* importer = jobData->Importer;

			ImportJobResult& result = jobData->Results[index];
			result.Id = GUIDGenerator::Generate();
			result.Name = GetAssetName(sourceFileData.Path, assetDesc.SubPath);

			// Write the asset file to the destination folder
			const std::filesystem::path assetFilePath = jobData->DestFolder / ToAssetFileName(result.Name, assetDesc.Type);
			AssetHeader header{
				.ID{ result.Id },
				.Type{ assetDesc.Type },
				.Version{ importer->GetVersion() }
			};
			AssetSource assetSource{
				.Path{ sourceFileData.Path },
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
			{
				result.Loaded = std::unexpected(ImportError{ ImportErrorCode::InvalidDestinationPath, std::format("Failed to write asset file '{}'", assetFilePath.string()) });
				return;
			}

			// Cook the asset data and write it to a separate file in the destination folder
			auto cookedBytes = importer->Cook(sourceFileData, assetDesc.SubPath, *assetDesc.DefaultProperties);
			if (!cookedBytes)
			{
				result.Loaded = std::unexpected(cookedBytes.error());
				return;
			}

			auto cookedDataPath = std::format("{}/{}.bin", jobData->DestFolder.string(), result.Id);
			auto writeCookedResult = Platform::WriteFile(cookedDataPath, *cookedBytes);
			if (!writeCookedResult)
			{
				result.Loaded = std::unexpected(ImportError{ ImportErrorCode::InvalidDestinationPath, std::format("Failed to write cooked data for asset of type {} from source file '{}' to '{}'", static_cast<int>(assetDesc.Type), sourceFileData.Path.string(), cookedDataPath) });
				return;
			}

			auto loadedAsset = loader->Load(result.Id, *cookedBytes);
			if (!loadedAsset)
			{
				result.Loaded = std::unexpected(ImportError{ ImportErrorCode::ImportFailed, std::format("Failed to load asset of type {} from source file '{}' after import", static_cast<int>(assetDesc.Type), sourceFileData.Path.string()) });
				return;
			}

			result.Loaded = std::move(*loadedAsset);
		}
	}

	AssetManager::AssetManager(const AssetManagerSpecification& spec)
		: m_Specification(spec), m_JobSystem(spec.JobSystem), m_Registry(ScopedPtr<AssetRegistry>::Create())
	{
		m_Registry->Scan(m_Specification.AssetDirectory);
	}

	AssetManager::~AssetManager() = default;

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

		size_t numAssets = discoveredAssets->size();

		// Find the appropriate loader for each discovered asset type
		std::vector<IAssetLoader*> loaders;
		loaders.reserve(numAssets);
		for (const auto& assetDesc : *discoveredAssets)
		{
			IAssetLoader* loader = FindLoader(assetDesc.Type);
			if (!loader)
				return std::unexpected(ImportError{ ImportErrorCode::NoLoaderFound, std::format("No loader found for source file '{}'", source.string()) });

			loaders.push_back(loader);
		}

		// Prepare job data and results
		std::vector<ImportJobResult> results(numAssets);
		ImportJobData jobData{
			.Descs = *discoveredAssets,
			.Loaders = loaders,
			.Results = results,
			.Importer = importer,
			.SourceFileData = sourceFileData,
			.DestFolder = destFolder
		};
		JobSpec spec{
			.EntryFunc = &ImportAssetJobFunc,
			.FuncData = reinterpret_cast<uintptr_t>(&jobData),
			.Name = ("Import Assets [" + std::to_string(numAssets) + "]").c_str()
		};
		m_JobSystem.WaitForJob(m_JobSystem.KickJobs(static_cast<uint32_t>(numAssets), spec));

		// TODO: In future handle multiple errors and return them all, but for now just return the first one
		for (const ImportJobResult& result : results)
		{
			if (!result.Loaded)
				return std::unexpected(result.Loaded.error());
		}

		std::vector<AssetID> importedAssetIDs;
		importedAssetIDs.reserve(numAssets);
		for (size_t i = 0; i < numAssets; ++i)
		{
			const ImportedAssetDesc& assetDesc = (*discoveredAssets)[i];
			const ImportJobResult& result = results[i];

			// Load the asset into memory and queue any gpu uploads if necessary
			auto createdAsset = loaders[i]->Create(result.Loaded->Get(), assetDesc.DefaultProperties.Get(), result.Name);
			if (!createdAsset)
				return std::unexpected(ImportError{ ImportErrorCode::AssetCreationFailed, std::format("Failed to create asset of type {} from source file '{}' after import", static_cast<int>(assetDesc.Type), source.string()) });

			// Register asset in registry
			AssetRegistryEntry entry{
				.ID{ result.Id },
				.Type{ assetDesc.Type },
				.Name{ result.Name },
				.AssetPath{ std::filesystem::path(destFolder / ToAssetFileName(result.Name, assetDesc.Type)).make_preferred() },
				.SourcePath{ std::filesystem::path(source).make_preferred() },
				.SubPath{ assetDesc.SubPath },
				.Flags{ AssetEntryFlags::Transient }
			};
			m_Registry->AddEntry(std::move(entry));

			importedAssetIDs.push_back(result.Id);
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