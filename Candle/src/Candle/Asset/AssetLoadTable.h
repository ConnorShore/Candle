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

		inline std::optional<uint32_t> ReserveFreeIndex()
		{
			// TODO: May keep free indicies vector or something
			// but just looping for now
			for (uint32_t i = 0; i < kMaxPendingLoads; ++i)
			{
				if (m_LoadTable[i].State == LoadEntryState::Free)
				{
					m_LoadTable[i].State.store(LoadEntryState::Reserved, std::memory_order_release);
					return i;
				}
			}

			return std::nullopt;
		}

		inline LoadEntry* GetEntry(uint32_t index)
		{
			CDL_CORE_ASSERT(index < kMaxPendingLoads, "Index must be within bounds");
			return &m_LoadTable[index];
		}

		inline bool IsAssetLoading(AssetID id)
		{
			for (const auto& entry : m_LoadTable)
			{
				if (entry.Main.AssetEntry.ID == id && entry.State.load(std::memory_order_acquire) != LoadEntryState::Free)
					return true;
			}
			return false;
		}

		inline std::span<LoadEntry*> GetLoadingEntries()
		{
			std::vector<LoadEntry*> loadingEntries;
			for (auto& entry : m_LoadTable)
			{
				if (entry.State.load(std::memory_order_acquire) == LoadEntryState::Loading)
					loadingEntries.push_back(&entry);
			}
			return std::span<LoadEntry*>(loadingEntries.data(), loadingEntries.size());
		}

		inline std::span<LoadEntry*> GetReadyToCreateEntries()
		{
			for (uint32_t i = 0; i < kMaxPendingLoads; ++i)
			{
				if (m_LoadTable[i].State == LoadEntryState::ReadyToCreate)
					m_ReadyToCreateEntries.push_back(&m_LoadTable[i]);
			}

			return std::span<LoadEntry*>(m_ReadyToCreateEntries.data(), m_ReadyToCreateEntries.size());
		}

		inline void ClearReadyToCreateEntries()
		{
			m_ReadyToCreateEntries.clear();
		}

	private:
		std::array<LoadEntry, kMaxPendingLoads> m_LoadTable;		// Resize on creation
		std::vector<LoadEntry*> m_ReadyToCreateEntries;				// Filled on Update() with entries that are ready to be created
	};

}