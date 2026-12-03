#pragma once

#include "AssetRegistry.h"
#include "AssetProperties.h"
#include "IAssetLoader.h"

#include "Candle/Core/Job/JobTypes.h"
#include "Candle/Core/Memory/ScopedPtr.h"

#include <array>
#include <atomic>
#include <filesystem>
#include <optional>
#include <span>
#include <vector>
#include <cstdint>

namespace Candle {

	static constexpr size_t kMaxPendingLoads = 64;	// TODO: Will be higher in future

	enum class LoadEntryState { Free, Reserved, Loading, ReadyToCreate };

	// Only the main thread writes these. The load job reads AssetEntry, Loader and CookedPath, which are filled before it's kicked.
	struct LoadEntryMainData
	{
		AssetRegistryEntry AssetEntry;
		IAssetLoader* Loader{ nullptr };
		std::filesystem::path CookedPath;
		JobHandle Job;
		uint64_t UploadValue;	// Timeline value for transfer queue uploads, to ensure they are completed before the asset is used
	};

	// Only the load job touches these while State is Loading. It stores State last with release, and the main thread
	// takes them over once it sees ReadyToCreate.
	struct LoadEntryWorkerData
	{
		ScopedPtr<AssetProperties> Properties;
		ScopedPtr<LoadedAsset> LoadedAsset;
		std::optional<AssetLoadError> Error;
	};

	struct LoadEntry
	{
		std::atomic<LoadEntryState> State{ LoadEntryState::Free };
		LoadEntryMainData Main;
		LoadEntryWorkerData Worker;
	};

	// Table of assets to be loaded; fixed size so the entry pointers load jobs hold stay valid
	// Threading: main thread, except for what a load job does to its own entry (see LoadEntry)
	class AssetLoadTable
	{
	public:
		AssetLoadTable() = default;
		~AssetLoadTable() = default;

		std::optional<uint32_t> ReserveFreeIndex();
		void FreeEntry(LoadEntry& entry);
		LoadEntry* GetEntry(uint32_t index);

		bool IsAssetLoading(AssetID id);

		std::span<LoadEntry*> GetLoadingEntries();
		std::span<LoadEntry*> GetReadyToCreateEntries();
		void ClearReadyToCreateEntries();

	private:
		std::array<LoadEntry, kMaxPendingLoads> m_LoadTable;		// Resize on creation
		std::vector<LoadEntry*> m_ReadyToCreateEntries;				// Filled on Update() with entries that are ready to be created
	};

}
