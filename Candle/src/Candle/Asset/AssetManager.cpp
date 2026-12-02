#include "cdlpch.h"
#include "AssetManager.h"
#include "AssetSerializer.h"
#include "AssetRegistry.h"

#include "Candle/Platform/Platform.h"
#include "Candle/Utils/GUIDGenerator.h"
#include "Candle/Utils/Hash.h"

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
			std::optional<ImportError> Error;
		};

		struct ImportJobData
		{
			std::span<const ImportedAssetDesc> Descs;
			std::span<ImportJobResult> Results;
			IAssetImporter* Importer;
			const SourceFile& Source;
			const std::filesystem::path& DestFolder;
		};

		// Threading: job worker; each index writes only its own Results slot, which the main thread reads after WaitForJob
		void ImportAssetJobFunc(uintptr_t data, uint32_t index)
		{
			ImportJobData* jobData = reinterpret_cast<ImportJobData*>(data);
			const ImportedAssetDesc& assetDesc = jobData->Descs[index];
			const SourceFile& sourceFile = jobData->Source;
			IAssetImporter* importer = jobData->Importer;

			ImportJobResult& result = jobData->Results[index];
			result.Id = GUIDGenerator::Generate();
			result.Name = GetAssetName(jobData->Source.Path, assetDesc.SubPath);

			// Write the asset file to the destination folder
			const std::filesystem::path assetFilePath = jobData->DestFolder / ToAssetFileName(result.Name, assetDesc.Type);
			AssetHeader header{
				.ID{ result.Id },
				.Type{ assetDesc.Type },
				.Version{ importer->GetVersion() }
			};
			AssetSource assetSource{
				.Path{ jobData->Source.Path },
				.SubPath{ assetDesc.SubPath },
				.Hash{ Hash::HH3_Hash64(jobData->Source.Path.string().c_str(), jobData->Source.Path.string().size()) }	// TODO NOW: Calculate hash of source file for change detection
			};
			AssetFile assetFile{
				.Header{ header },
				.Source{ assetSource },
				.Properties{ assetDesc.DefaultProperties.Get() }
			};
			auto writeResult = AssetSerializer::Serialize(assetFilePath, assetFile);
			if (!writeResult)
			{
				result.Error = ImportError{ ImportErrorCode::InvalidDestinationPath, std::format("Failed to write asset file '{}'", assetFilePath.string()) };
				return;
			}

			// Cook the asset data and write it to a separate file in the destination folder
			auto cookedBytes = importer->Cook(sourceFile, assetDesc.SubPath, *assetDesc.DefaultProperties);
			if (!cookedBytes)
			{
				result.Error = std::move(cookedBytes.error());
				return;
			}

			const std::filesystem::path cookedDataPath = jobData->DestFolder / ToCookedFileName(result.Id);
			auto writeCookedResult = Platform::WriteFile(cookedDataPath, *cookedBytes);
			if (!writeCookedResult)
				result.Error = ImportError{ ImportErrorCode::InvalidDestinationPath, std::format("Failed to write cooked data for asset of type {} from source file '{}' to '{}'", static_cast<int>(assetDesc.Type), sourceFile.Path.string(), cookedDataPath.string()) };
		}

		// Threading: any thread, so a LoadAsync job can run it too; touches only what it's handed
		std::expected<ScopedPtr<LoadedAsset>, AssetLoadError> ReadAsset(AssetID id, IAssetLoader& loader, const std::filesystem::path& assetPath, const std::filesystem::path& cookedPath, AssetProperties& properties)
		{
			// Only the properties are needed from the asset file
			auto assetFile = AssetSerializer::Deserialize(assetPath, AssetFile{ .Properties{ &properties } });
			if (!assetFile)
				return std::unexpected(AssetLoadError{ AssetLoadErrorCode::ReadFailed, assetFile.error() });

			auto cookedBytes = Platform::ReadFile(cookedPath);
			if (!cookedBytes)
				return std::unexpected(AssetLoadError{ AssetLoadErrorCode::ReadFailed, std::format("Failed to read cooked data '{}': {} (OS error {})", cookedPath.string(), ToString(cookedBytes.error().Code), cookedBytes.error().OSError) });

			return loader.Load(id, *cookedBytes);
		}
	}

	AssetManager::AssetManager(const AssetManagerSpecification& spec)
		: m_Specification(spec), m_JobSystem(spec.JobSystem), m_Registry(ScopedPtr<AssetRegistry>::Create())
	{
		m_Registry->Scan(m_Specification.AssetDirectory);
	}

	AssetManager::~AssetManager()
	{
		// Unload all loaded assets
		for (const auto& [id, asset] : m_LoadedAssets)
		{
			IAssetLoader* loader = FindLoader(asset->GetType());
			if (loader)
				loader->Unload(*asset);
		}
	}

	std::expected<std::vector<AssetID>, ImportError> AssetManager::Import(const std::filesystem::path& source, const std::filesystem::path& destFolder)
	{
		auto sourceFileData = Platform::ReadFile(source);
		if (!sourceFileData)
			return std::unexpected(ImportError{ ImportErrorCode::InvalidSourcePath, std::format("Failed to read source file '{}'", source.string()) });

		SourceFile sourceFile{
			.Path{ source },
			.Bytes{ std::move(*sourceFileData) }
		};
		auto discoveredAssets = DiscoverAssets(sourceFile, destFolder);
		if (!discoveredAssets)
			return std::unexpected(discoveredAssets.error());

		// Check if any of the discovered assets already exist in the registry
		for (const auto& assetDesc : discoveredAssets->Descs)
		{
			if (m_Registry->GetEntry(source.string(), assetDesc.SubPath))
				return std::unexpected(ImportError{ ImportErrorCode::AssetAlreadyExists, std::format("An asset with the same source file '{}' and subpath '{}' already exists", source.string(), assetDesc.SubPath) });
		}

		// Import the assets and return their IDs
		return ImportAssets(*discoveredAssets, destFolder);
	}

	std::expected<std::vector<AssetID>, ImportError> AssetManager::FindOrImport(const std::filesystem::path& source, const std::filesystem::path& destFolder)
	{
		auto sourceFileData = Platform::ReadFile(source);
		if (!sourceFileData)
			return std::unexpected(ImportError{ ImportErrorCode::InvalidSourcePath, std::format("Failed to read source file '{}'", source.string()) });

		SourceFile sourceFile{
			.Path{ source },
			.Bytes{ std::move(*sourceFileData) }
		};
		auto discoveredAssets = DiscoverAssets(sourceFile, destFolder);
		if (!discoveredAssets)
			return std::unexpected(discoveredAssets.error());

		// If any of the discovered assets already exist in the registry, return their IDs
		std::vector<AssetID> existingAssetIDs;
		for (const auto& assetDesc : discoveredAssets->Descs)
		{
			if (auto existingEntry = m_Registry->GetEntry(sourceFile.Path.string(), assetDesc.SubPath))
				existingAssetIDs.push_back(existingEntry->ID);
		}

		// TODO: Import non-existing assets and return their IDs along with the existing ones. For now, just return existing IDs if any exist.
		if (!existingAssetIDs.empty())
			return existingAssetIDs;

		// Otherwise, import the assets and return their IDs
		return ImportAssets(*discoveredAssets, destFolder);
	}

	std::expected<void, ImportError> AssetManager::Reimport(AssetID id)
	{
		// Check registry and get its source file / sub path
		// Reimport the asset using the appropriate importer
		// Update the asset file
		// Delete cooked data file and re-cook it
		// Reload the asset into memory and queue any GPU uploads if necessary
		return std::unexpected(ImportError{ ImportErrorCode::ImportFailed, "Reimport is not yet implemented" });
	}

	void AssetManager::RegisterLoader(ScopedPtr<IAssetLoader> loader)
	{
		m_AssetLoaders.push_back(std::move(loader));
	}

	void AssetManager::RegisterImporter(ScopedPtr<IAssetImporter> importer)
	{
		m_AssetImporters.push_back(std::move(importer));
	}

	std::expected<AssetManager::DiscoverAssetsResult, ImportError> AssetManager::DiscoverAssets(const SourceFile& sourceFile, const std::filesystem::path& destFolder)
	{
		IAssetImporter* importer = FindImporter(sourceFile.Path.extension().string());
		if (!importer)
			return std::unexpected(ImportError{ ImportErrorCode::NoImporterFound, std::format("No importer found for source file '{}'", sourceFile.Path.string()) });

		auto discoveredAssets = importer->Discover(sourceFile);
		if (!discoveredAssets)
			return std::unexpected(discoveredAssets.error());

		return DiscoverAssetsResult{ importer, std::move(*discoveredAssets), sourceFile };
	}

	std::expected<std::vector<Candle::AssetID>, Candle::ImportError> AssetManager::ImportAssets(const DiscoverAssetsResult& discoveredAssets, const std::filesystem::path& destFolder)
	{
		size_t numAssets = discoveredAssets.Descs.size();
		std::filesystem::path source = discoveredAssets.Source.Path;

		for (const auto& assetDesc : discoveredAssets.Descs)
		{
			if (m_Registry->GetEntry(source.string(), assetDesc.SubPath))
				return std::unexpected(ImportError{ ImportErrorCode::AssetAlreadyExists, std::format("An asset with the same source file '{}' and sub path '{}' already exists", source.string(), assetDesc.SubPath) });
		}

		// Prepare job data and results
		std::vector<ImportJobResult> results(numAssets);
		ImportJobData jobData{
			.Descs = discoveredAssets.Descs,
			.Results = results,
			.Importer = discoveredAssets.Importer,
			.Source = discoveredAssets.Source,
			.DestFolder = destFolder
		};
		JobSpec spec{
			.EntryFunc = &ImportAssetJobFunc,
			.FuncData = reinterpret_cast<uintptr_t>(&jobData),
			.Name = "Import Assets"	// The job system keeps the pointer and reads it after this returns, so it has to outlive the job
		};
		m_JobSystem.WaitForJob(m_JobSystem.KickJobs(static_cast<uint32_t>(numAssets), spec));

		// TODO: In future handle multiple errors and return them all, but for now just return the first one
		for (const ImportJobResult& result : results)
		{
			if (result.Error)
				return std::unexpected(*result.Error);
		}

		std::vector<AssetID> importedAssetIDs;
		importedAssetIDs.reserve(numAssets);
		for (size_t i = 0; i < numAssets; ++i)
		{
			const ImportedAssetDesc& assetDesc = discoveredAssets.Descs[i];
			const ImportJobResult& result = results[i];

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

	std::expected<Asset*, AssetLoadError> AssetManager::LoadAsset(AssetID id, AssetType type)
	{
		auto registryEntry = m_Registry->GetEntry(id);
		if (!registryEntry)
			return std::unexpected(AssetLoadError{ AssetLoadErrorCode::AssetNotFound, std::format("Asset with ID {} not found in registry", id) });

		if (registryEntry->Type != type)
			return std::unexpected(AssetLoadError{ AssetLoadErrorCode::TypeMismatch, std::format("Asset with ID {} is a {}, not a {}", id, AssetTypeToTag(registryEntry->Type), AssetTypeToTag(type)) });

		// If the asset is already loaded, return it
		if (auto it = m_LoadedAssets.find(id); it != m_LoadedAssets.end())
			return it->second.Get();

		IAssetLoader* loader = FindLoader(type);
		if (!loader)
			return std::unexpected(AssetLoadError{ AssetLoadErrorCode::NoLoaderFound, std::format("No loader found for asset type {}", AssetTypeToTag(type)) });

		// Import writes the cooked file next to the asset file
		ScopedPtr<AssetProperties> properties = loader->CreateProperties();
		std::filesystem::path cookedPath = registryEntry->AssetPath.parent_path() / ToCookedFileName(id);
		auto loadedAsset = ReadAsset(id, *loader, registryEntry->AssetPath, cookedPath, *properties);
		if (!loadedAsset)
			return std::unexpected(std::move(loadedAsset.error()));

		auto createdAsset = loader->Create(loadedAsset->Get(), properties.Get(), registryEntry->Name);
		if (!createdAsset)
			return std::unexpected(std::move(createdAsset.error()));

		Asset* asset = createdAsset->Get();
		m_LoadedAssets.emplace(id, std::move(*createdAsset));
		return asset;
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

}