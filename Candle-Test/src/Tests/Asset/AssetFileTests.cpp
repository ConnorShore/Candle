// Asset file naming: "<name>.<type tag>.casset", so a scan only matches one extension and the type is still in the name.

#include "TestFramework.h"
#include "TestHelpers.h"

#include <Candle/Asset/AssetFile.h>

#include <string>

using namespace Candle;
using Candle::Test::Type::Unit;

CDL_TEST_CASE(AssetFile, FileNameCarriesTheTypeTag, Unit)
{
	CDL_EXPECT(ToAssetFileName("box", AssetType::Texture) == "box.tex.casset");
	CDL_EXPECT(ToAssetFileName("box", AssetType::Mesh) == "box.mesh.casset");
	CDL_EXPECT_EQ(ToAssetFileName("box", AssetType::Texture).extension(), std::filesystem::path(kAssetFileExtension));
}

// Blender names copies "Cube.001", so only the type tag and extension may come off.
CDL_TEST_CASE(AssetFile, NameSurvivesTheRoundTripThroughItsFileName, Unit)
{
	for (const std::string name : { "box", "Cube.001", "a.b.c" })
		CDL_EXPECT_EQ(AssetNameFromFile(ToAssetFileName(name, AssetType::Mesh)), name);
}
