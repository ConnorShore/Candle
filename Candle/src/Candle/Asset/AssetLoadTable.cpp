#include "cdlpch.h"
#include "AssetLoadTable.h"

namespace Candle {

	std::optional<uint32_t> AssetLoadTable::ReserveFreeIndex()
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

	void AssetLoadTable::FreeEntry(LoadEntry& entry)
	{
		CDL_CORE_ASSERT(&entry >= m_LoadTable.data() && &entry < m_LoadTable.data() + kMaxPendingLoads, "Entry must belong to this table");
		CDL_CORE_ASSERT(entry.State.load(std::memory_order_acquire) != LoadEntryState::Loading, "A loading entry still belongs to its job");

		entry.Main = {};
		entry.Worker = {};
		entry.State.store(LoadEntryState::Free, std::memory_order_release);
	}

	LoadEntry* AssetLoadTable::GetEntry(uint32_t index)
	{
		CDL_CORE_ASSERT(index < kMaxPendingLoads, "Index must be within bounds");
		return &m_LoadTable[index];
	}

	bool AssetLoadTable::IsAssetLoading(AssetID id)
	{
		for (const auto& entry : m_LoadTable)
		{
			if (entry.Main.AssetEntry.ID == id && entry.State.load(std::memory_order_acquire) != LoadEntryState::Free)
				return true;
		}
		return false;
	}

	std::span<LoadEntry*> AssetLoadTable::GetLoadingEntries()
	{
		std::vector<LoadEntry*> loadingEntries;
		for (auto& entry : m_LoadTable)
		{
			if (entry.State.load(std::memory_order_acquire) == LoadEntryState::Loading)
				loadingEntries.push_back(&entry);
		}
		return std::span<LoadEntry*>(loadingEntries.data(), loadingEntries.size());
	}

	std::span<LoadEntry*> AssetLoadTable::GetReadyToCreateEntries()
	{
		for (uint32_t i = 0; i < kMaxPendingLoads; ++i)
		{
			if (m_LoadTable[i].State == LoadEntryState::ReadyToCreate)
				m_ReadyToCreateEntries.push_back(&m_LoadTable[i]);
		}

		return std::span<LoadEntry*>(m_ReadyToCreateEntries.data(), m_ReadyToCreateEntries.size());
	}

	void AssetLoadTable::ClearReadyToCreateEntries()
	{
		m_ReadyToCreateEntries.clear();
	}

}
