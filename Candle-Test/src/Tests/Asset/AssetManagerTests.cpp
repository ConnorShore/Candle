// AssetManager over a stub importer and loader in a temp folder: importing, finding what was imported, and loading it
// on the main thread or through a job.

#include "TestFramework.h"
#include "TestHelpers.h"
#include "AssetTestHelpers.h"

#include <Candle/Asset/AssetFile.h>
#include <Candle/Asset/AssetLoadTable.h>
#include <Candle/Asset/AssetManager.h>
#include <Candle/Platform/Platform.h>

#include <algorithm>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using namespace Candle;
using namespace Candle::Test;
using Candle::Test::Type::Unit;

namespace {

	struct TestAssets
	{
		explicit TestAssets(bool withLoader = true)
		{
			Manager.RegisterImporter(ScopedPtr<StubImporter>::Create());
			if (withLoader)
				Manager.RegisterLoader(ScopedPtr<TextureStubLoader>::Create(Record));
		}

		std::filesystem::path WriteSource(std::string_view name, std::string_view contents)
		{
			const std::filesystem::path path = Folder / name;
			CDL_CHECK(Platform::WriteFile(path, std::as_bytes(std::span(contents))).has_value());
			return path;
		}

		AssetHandle<TextureStub> Import(std::string_view name, std::string_view contents)
		{
			auto ids = Manager.FindOrImport(WriteSource(name, contents), Folder.Path());
			CDL_CHECK_MSG(ids.has_value(), ids.error().Message);
			CDL_CHECK_EQ(ids->size(), 1u);
			return { ids->front() };
		}

		// LoadAsync hands back nothing to wait on, so this polls
		AssetStatus UpdateUntilSettled(AssetHandle<TextureStub> handle)
		{
			const Tick start = Platform::GetTick();
			while (Manager.GetStatus(handle) == AssetStatus::Loading && Platform::ToMilliseconds(start, Platform::GetTick()) < 5000.0 * PerfScale())
			{
				Manager.Update();
				Platform::YieldCurrentThread();
			}
			return Manager.GetStatus(handle);
		}

		TempDirectory Folder;
		StartedJobSystem Jobs;
		LoaderRecord Record;	// Before the manager, which unloads through the loader as it's destroyed
		AssetManager Manager{ { .AssetDirectory = Folder.Path(), .JobSystem = Jobs.Get() } };
	};

	bool Logged(const LoggerFixture& logs, LogLevel level, std::string_view text)
	{
		return std::ranges::any_of(logs.Records, [&](const LogRecord& record) {
			return record.Level == level && std::string_view(record.Message).contains(text);
		});
	}

}

CDL_TEST_CASE(AssetManager, FindOrImportWritesTheAssetFileAndItsCookedData, Unit)
{
	TestAssets test;

	const AssetHandle<TextureStub> brick = test.Import("Brick.stub", "brick");

	CDL_EXPECT(Platform::FileExists(test.Folder / ToAssetFileName("Brick", TextureStub::kType)));
	CDL_EXPECT(Platform::FileExists(test.Folder / ToCookedFileName(brick.ID)));
	CDL_EXPECT_EQ(test.Manager.GetStatus(brick), AssetStatus::Unloaded);
}

CDL_TEST_CASE(AssetManager, FindOrImportFindsWhatItImportedBefore, Unit)
{
	TestAssets test;

	const AssetHandle<TextureStub> first = test.Import("Brick.stub", "brick");
	const AssetHandle<TextureStub> second = test.Import("Brick.stub", "brick");

	CDL_EXPECT_EQ(first.ID, second.ID);
}

// The registry is rebuilt from the asset files on disk, so a later run finds what an earlier one imported.
CDL_TEST_CASE(AssetManager, ANewManagerFindsWhatWasImportedIntoItsFolder, Unit)
{
	TestAssets test;
	const AssetHandle<TextureStub> brick = test.Import("Brick.stub", "brick");

	AssetManager rescanned({ .AssetDirectory = test.Folder.Path(), .JobSystem = test.Jobs.Get() });
	rescanned.RegisterImporter(ScopedPtr<StubImporter>::Create());
	auto ids = rescanned.FindOrImport(test.Folder / "Brick.stub", test.Folder.Path());

	CDL_CHECK_MSG(ids.has_value(), ids.error().Message);
	CDL_EXPECT(*ids == std::vector<AssetID>{ brick.ID });
}

CDL_TEST_CASE(AssetManager, ImportingTheSameSourceAgainIsAnError, Unit)
{
	TestAssets test;
	test.Import("Brick.stub", "brick");

	auto again = test.Manager.Import(test.Folder / "Brick.stub", test.Folder.Path());

	CDL_CHECK_FALSE(again.has_value());
	CDL_EXPECT_EQ(again.error().Code, ImportErrorCode::AssetAlreadyExists);
}

CDL_TEST_CASE(AssetManager, FindOrImportOfAMissingSourceFails, Unit)
{
	TestAssets test;

	auto ids = test.Manager.FindOrImport(test.Folder / "Missing.stub", test.Folder.Path());

	CDL_CHECK_FALSE(ids.has_value());
	CDL_EXPECT_EQ(ids.error().Code, ImportErrorCode::InvalidSourcePath);
}

CDL_TEST_CASE(AssetManager, FindOrImportWithoutAnImporterForTheExtensionFails, Unit)
{
	TestAssets test;

	auto ids = test.Manager.FindOrImport(test.WriteSource("Brick.unknown", "brick"), test.Folder.Path());

	CDL_CHECK_FALSE(ids.has_value());
	CDL_EXPECT_EQ(ids.error().Code, ImportErrorCode::NoImporterFound);
}

CDL_TEST_CASE(AssetManager, LoadCreatesTheAssetFromWhatImportCooked, Unit)
{
	TestAssets test;
	const AssetHandle<TextureStub> brick = test.Import("Brick.stub", "brick");

	auto loaded = test.Manager.Load(brick);

	CDL_CHECK_MSG(loaded.has_value(), loaded.error().Message);
	CDL_EXPECT_EQ((*loaded)->Contents, std::string("brick"));
	CDL_EXPECT_EQ((*loaded)->Name, std::string("Brick"));
	CDL_EXPECT(test.Manager.Get(brick) == *loaded);
	CDL_EXPECT_EQ(test.Manager.GetStatus(brick), AssetStatus::Loaded);
}

CDL_TEST_CASE(AssetManager, LoadingALoadedAssetReturnsItAgain, Unit)
{
	TestAssets test;
	const AssetHandle<TextureStub> brick = test.Import("Brick.stub", "brick");

	auto first = test.Manager.Load(brick);
	auto second = test.Manager.Load(brick);

	CDL_CHECK(first.has_value() && second.has_value());
	CDL_EXPECT(*first == *second);
	CDL_EXPECT_EQ(test.Record.Created.size(), 1u);
}

CDL_TEST_CASE(AssetManager, LoadAsTheWrongTypeIsATypeMismatch, Unit)
{
	TestAssets test;
	const AssetHandle<TextureStub> brick = test.Import("Brick.stub", "brick");

	auto loaded = test.Manager.Load(AssetHandle<MaterialStub>{ brick.ID });

	CDL_CHECK_FALSE(loaded.has_value());
	CDL_EXPECT_EQ(loaded.error().Code, AssetLoadErrorCode::TypeMismatch);
}

CDL_TEST_CASE(AssetManager, AnUnknownIdIsInvalidAndNotFound, Unit)
{
	TestAssets test;
	const AssetHandle<TextureStub> unknown{ 12345 };

	auto loaded = test.Manager.Load(unknown);

	CDL_EXPECT_EQ(test.Manager.GetStatus(unknown), AssetStatus::Invalid);
	CDL_CHECK_FALSE(loaded.has_value());
	CDL_EXPECT_EQ(loaded.error().Code, AssetLoadErrorCode::AssetNotFound);
}

CDL_TEST_CASE(AssetManager, LoadWithoutALoaderForTheTypeFails, Unit)
{
	TestAssets test(false);
	const AssetHandle<TextureStub> brick = test.Import("Brick.stub", "brick");

	auto loaded = test.Manager.Load(brick);

	CDL_CHECK_FALSE(loaded.has_value());
	CDL_EXPECT_EQ(loaded.error().Code, AssetLoadErrorCode::NoLoaderFound);
}

CDL_TEST_CASE(AssetManager, LoadReturnsTheLoadersErrorAndLeavesTheAssetUnloaded, Unit)
{
	TestAssets test;
	const AssetHandle<TextureStub> broken = test.Import("Broken.stub", kFailLoad);

	auto loaded = test.Manager.Load(broken);

	CDL_CHECK_FALSE(loaded.has_value());
	CDL_EXPECT_EQ(loaded.error().Code, AssetLoadErrorCode::InvalidCookedData);
	CDL_EXPECT_EQ(test.Manager.GetStatus(broken), AssetStatus::Unloaded);
}

// The load runs on a worker, and only Update on the main thread creates the asset from it
CDL_TEST_CASE(AssetManager, LoadAsyncIsLoadingUntilUpdateCreatesIt, Unit)
{
	TestAssets test;
	const AssetHandle<TextureStub> brick = test.Import("Brick.stub", "brick");

	test.Manager.LoadAsync(brick);
	CDL_EXPECT_EQ(test.Manager.GetStatus(brick), AssetStatus::Loading);
	CDL_EXPECT(test.Manager.Get(brick) == nullptr);

	CDL_CHECK_EQ(test.UpdateUntilSettled(brick), AssetStatus::Loaded);
	const TextureStub* texture = test.Manager.Get(brick);
	CDL_CHECK(texture != nullptr);
	CDL_EXPECT_EQ(texture->Contents, std::string("brick"));
}

CDL_TEST_CASE(AssetManager, AFailedAsyncLoadIsLoggedAndLeavesTheAssetUnloaded, Unit)
{
	LoggerFixture logs(LogLevel::Error, static_cast<uint16_t>(LogChannel::Asset));
	{
		TestAssets test;
		const AssetHandle<TextureStub> broken = test.Import("Broken.stub", kFailLoad);

		test.Manager.LoadAsync(broken);

		CDL_EXPECT_EQ(test.UpdateUntilSettled(broken), AssetStatus::Unloaded);
		CDL_EXPECT(test.Record.Created.empty());
		CDL_CHECK(Logger::Flush());
	}
	CDL_EXPECT(Logged(logs, LogLevel::Error, "Failed to load asset"));
}

CDL_TEST_CASE(AssetManager, AFailedAsyncCreateIsLoggedAndLeavesTheAssetUnloaded, Unit)
{
	LoggerFixture logs(LogLevel::Error, static_cast<uint16_t>(LogChannel::Asset));
	{
		TestAssets test;
		const AssetHandle<TextureStub> broken = test.Import("Broken.stub", kFailCreate);

		test.Manager.LoadAsync(broken);

		CDL_EXPECT_EQ(test.UpdateUntilSettled(broken), AssetStatus::Unloaded);
		CDL_CHECK(Logger::Flush());
	}
	CDL_EXPECT(Logged(logs, LogLevel::Error, "Failed to create asset"));
}

// More failed loads than the table has entries, so every failure must hand its entry back for the next load to start.
CDL_TEST_CASE(AssetManager, FailedAsyncLoadsFreeTheirLoadEntries, Unit)
{
	TestAssets test;
	const AssetHandle<TextureStub> broken = test.Import("Broken.stub", kFailCreate);

	for (size_t i = 0; i <= kMaxPendingLoads; ++i)
	{
		test.Manager.LoadAsync(broken);
		CDL_CHECK_EQ(test.Manager.GetStatus(broken), AssetStatus::Loading);
		CDL_CHECK_EQ(test.UpdateUntilSettled(broken), AssetStatus::Unloaded);
	}
}

CDL_TEST_CASE(AssetManager, DestroyingTheManagerUnloadsWhatItCreated, Unit)
{
	LoaderRecord record;
	{
		TestAssets test(false);
		test.Manager.RegisterLoader(ScopedPtr<TextureStubLoader>::Create(record));
		const AssetHandle<TextureStub> brick = test.Import("Brick.stub", "brick");
		CDL_CHECK(test.Manager.Load(brick).has_value());
	}

	CDL_EXPECT(record.Unloaded == std::vector<std::string>{ "Brick" });
}
