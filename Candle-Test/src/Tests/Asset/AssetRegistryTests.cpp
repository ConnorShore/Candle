// AssetRegistry as an index of the asset files on disk: a scan rebuilds it from their headers, and an import over an existing
// file replaces that file's entry.

#include "TestFramework.h"
#include "TestHelpers.h"

#include <Candle/Asset/AssetRegistry.h>
#include <Candle/Asset/AssetSerializer.h>

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

using namespace Candle;
using namespace Candle::Test;
using Candle::Test::Type::Unit;

namespace {

	struct EmptyProperties : AssetProperties
	{
		void Read(ryml::ConstNodeRef) override {}
		void Write(ryml::NodeRef) const override {}
	};

	// No source makes it a built-in asset
	void WriteAssetFile(const std::filesystem::path& path, AssetID id, AssetType type, std::optional<AssetSource> source = std::nullopt)
	{
		EmptyProperties properties;
		const AssetFile assetFile{
			.Header{ .ID{ id }, .Type{ type }, .Version{ 1 } },
			.Source{ std::move(source) },
			.Properties{ &properties }
		};
		CDL_CHECK(AssetSerializer::Serialize(path, assetFile).has_value());
	}

	AssetSource SourceAt(const std::filesystem::path& path, std::string subPath = {})
	{
		return { .Path{ path }, .SubPath{ std::move(subPath) }, .Hash{ 0 } };
	}

	AssetRegistryEntry EntryFor(AssetID id, const std::filesystem::path& assetPath)
	{
		return { .ID{ id }, .Type{ AssetType::Texture }, .Name{ "box" }, .AssetPath{ assetPath }, .Flags{ AssetEntryFlags::None } };
	}

}

CDL_TEST_CASE(AssetRegistry, ScanFillsAnEntryFromTheFilesHeaderSourceAndName, Unit)
{
	TempDirectory dir;
	CDL_CHECK(Platform::WriteFile(dir / "model.gltf", {}).has_value());
	CDL_CHECK(Platform::CreateDirectories(dir / "cache").has_value());
	WriteAssetFile(dir / "cache" / "Cube.001.mesh.casset", 42, AssetType::Mesh, SourceAt(dir / "model.gltf", "meshes/Cube.001"));

	AssetRegistry registry;
	registry.Scan(dir.Path());

	CDL_CHECK_EQ(registry.GetEntries().size(), 1u);
	const auto entry = registry.GetEntry(42);
	CDL_CHECK(entry.has_value());
	CDL_EXPECT_EQ(entry->Type, AssetType::Mesh);
	CDL_EXPECT_EQ(entry->Name, std::string("Cube.001"));
	CDL_EXPECT(entry->AssetPath == dir / "cache" / "Cube.001.mesh.casset");
	CDL_EXPECT(entry->SourcePath == dir / "model.gltf");
	CDL_EXPECT_EQ(entry->SubPath, std::string("meshes/Cube.001"));
	CDL_EXPECT_EQ(entry->Flags, AssetEntryFlags::None);
}

// Cooked data and old-style asset files sit in the same folders; they aren't YAML, so parsing one would fail the scan.
CDL_TEST_CASE(AssetRegistry, ScanOnlyReadsAssetFiles, Unit)
{
	TempDirectory dir;
	const std::vector<std::byte> notYaml(16, std::byte{ 0xFF });
	WriteAssetFile(dir / "box.tex.casset", 7, AssetType::Texture);
	CDL_CHECK(Platform::WriteFile(dir / "7.bin", notYaml).has_value());
	CDL_CHECK(Platform::WriteFile(dir / "box.ctex", notYaml).has_value());

	AssetRegistry registry;
	registry.Scan(dir.Path());

	CDL_CHECK_EQ(registry.GetEntries().size(), 1u);
	CDL_EXPECT(registry.GetEntry(7).has_value());
}

CDL_TEST_CASE(AssetRegistry, ScanFlagsAnEntryWhoseSourceIsGone, Unit)
{
	TempDirectory dir;
	WriteAssetFile(dir / "box.tex.casset", 7, AssetType::Texture, SourceAt(dir / "box.jpg"));

	AssetRegistry registry;
	registry.Scan(dir.Path());

	const auto entry = registry.GetEntry(7);
	CDL_CHECK(entry.has_value());
	CDL_EXPECT_EQ(entry->Flags, AssetEntryFlags::MissingSource);
}

// Nothing to go missing, so no flag.
CDL_TEST_CASE(AssetRegistry, ScanOfABuiltInAssetHasNoSource, Unit)
{
	TempDirectory dir;
	WriteAssetFile(dir / "white.tex.casset", 1, AssetType::Texture);

	AssetRegistry registry;
	registry.Scan(dir.Path());

	const auto entry = registry.GetEntry(1);
	CDL_CHECK(entry.has_value());
	CDL_EXPECT(entry->SourcePath.empty());
	CDL_EXPECT(entry->SubPath.empty());
	CDL_EXPECT_EQ(entry->Flags, AssetEntryFlags::None);
}

// Copying an asset file in Explorer copies its ID. One of the two is kept, which depends on listing order, and the
// other is worth a warning rather than a silent overwrite.
CDL_TEST_CASE(AssetRegistry, ScanKeepsOneOfTwoFilesSharingAnIdAndWarns, Unit)
{
	LoggerFixture logs(LogLevel::Warn, static_cast<uint16_t>(LogChannel::Asset));
	TempDirectory dir;
	{
		WriteAssetFile(dir / "box.tex.casset", 7, AssetType::Texture);
		WriteAssetFile(dir / "box copy.tex.casset", 7, AssetType::Texture);

		AssetRegistry registry;
		registry.Scan(dir.Path());

		CDL_CHECK_EQ(registry.GetEntries().size(), 1u);
		const auto entry = registry.GetEntry(7);
		CDL_CHECK(entry.has_value());
		CDL_EXPECT(entry->AssetPath == dir / "box.tex.casset" || entry->AssetPath == dir / "box copy.tex.casset");
		CDL_CHECK(Logger::Flush());
	}

	bool warned = false;
	for (size_t i = 0; i < logs.Records.size(); ++i)
	{
		if (logs.Records[i].Level == LogLevel::Warn && JoinedMessage(logs.Records, i).contains("same ID"))
			warned = true;
	}
	CDL_EXPECT(warned);
}

// The files are the source of truth, so a rescan drops entries for files that are gone and anything added since.
CDL_TEST_CASE(AssetRegistry, ScanReplacesEveryEntryThatWasThere, Unit)
{
	TempDirectory dir;
	WriteAssetFile(dir / "box.tex.casset", 1, AssetType::Texture);
	WriteAssetFile(dir / "brick.tex.casset", 2, AssetType::Texture);

	AssetRegistry registry;
	registry.Scan(dir.Path());
	registry.AddEntry(EntryFor(3, dir / "added.tex.casset"));
	std::filesystem::remove(dir / "brick.tex.casset");

	registry.Scan(dir.Path());

	CDL_EXPECT_EQ(registry.GetEntries().size(), 1u);
	CDL_EXPECT(registry.GetEntry(1).has_value());
	CDL_EXPECT_FALSE(registry.GetEntry(2).has_value());
	CDL_EXPECT_FALSE(registry.GetEntry(3).has_value());
}

CDL_TEST_CASE(AssetRegistry, ScanOfAMissingDirectoryLeavesItEmpty, Unit)
{
	TempDirectory dir;
	AssetRegistry registry;
	registry.AddEntry(EntryFor(1, dir / "box.tex.casset"));

	registry.Scan(dir / "no-such-dir");

	CDL_EXPECT(registry.GetEntries().empty());
}

// An import over an existing asset file writes a new ID into it, which leaves the old ID pointing at nothing.
CDL_TEST_CASE(AssetRegistry, AddEntryReplacesTheEntryForTheSameAssetFile, Unit)
{
	TempDirectory dir;
	AssetRegistry registry;
	registry.AddEntry(EntryFor(1, dir / "box.tex.casset"));
	registry.AddEntry(EntryFor(2, dir / "brick.tex.casset"));

	registry.AddEntry(EntryFor(3, dir / "box.tex.casset"));

	CDL_EXPECT_EQ(registry.GetEntries().size(), 2u);
	CDL_EXPECT_FALSE(registry.GetEntry(1).has_value());
	CDL_EXPECT(registry.GetEntry(2).has_value());
	CDL_EXPECT(registry.GetEntry(3).has_value());
}
