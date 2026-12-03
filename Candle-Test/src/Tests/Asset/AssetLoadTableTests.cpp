#include "TestFramework.h"

#include <Candle/Asset/AssetLoadTable.h>

#include <atomic>
#include <cstdint>
#include <optional>

using namespace Candle;
using Candle::Test::Type::Unit;

namespace {

	struct EmptyProperties : AssetProperties
	{
		void Read(ryml::ConstNodeRef) override {}
		void Write(ryml::NodeRef) const override {}
	};

	void FillAsLoaded(LoadEntry& entry, AssetID id)
	{
		entry.Main.AssetEntry.ID = id;
		entry.Worker.Properties = ScopedPtr<EmptyProperties>::Create();
		entry.Worker.LoadedAsset = ScopedPtr<LoadedAsset>::Create();
		entry.Worker.Error = AssetLoadError{ AssetLoadErrorCode::ReadFailed, "Read failed" };
		entry.State.store(LoadEntryState::ReadyToCreate, std::memory_order_release);
	}

}

CDL_TEST_CASE(AssetLoadTable, FreeEntryDropsWhatTheLoadLeftAndFreesTheSlot, Unit)
{
	AssetLoadTable table;
	std::optional<uint32_t> index = table.ReserveFreeIndex();
	CDL_CHECK(index.has_value());

	LoadEntry* entry = table.GetEntry(*index);
	FillAsLoaded(*entry, 42);
	CDL_CHECK(table.IsAssetLoading(42));

	table.FreeEntry(*entry);

	CDL_EXPECT(entry->State.load() == LoadEntryState::Free);
	CDL_EXPECT(entry->Worker.Properties.Get() == nullptr);
	CDL_EXPECT(entry->Worker.LoadedAsset.Get() == nullptr);
	CDL_EXPECT_FALSE(entry->Worker.Error.has_value());
	CDL_EXPECT_EQ(entry->Main.AssetEntry.ID, kInvalidAssetID);
	CDL_EXPECT_FALSE(table.IsAssetLoading(42));
}

CDL_TEST_CASE(AssetLoadTable, FreedSlotIsReservedAgainOnceTheTableIsFull, Unit)
{
	AssetLoadTable table;
	for (size_t i = 0; i < kMaxPendingLoads; ++i)
		CDL_CHECK(table.ReserveFreeIndex().has_value());
	CDL_CHECK_FALSE(table.ReserveFreeIndex().has_value());

	table.FreeEntry(*table.GetEntry(5));

	std::optional<uint32_t> index = table.ReserveFreeIndex();
	CDL_CHECK(index.has_value());
	CDL_EXPECT_EQ(*index, 5u);
}
