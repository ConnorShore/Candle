// StbImporter on files the test writes: one texture a file, with default properties guessed from its name, and an error
// naming the file when it can't be decoded. No GPU, so Unit.

#include "TestFramework.h"
#include "TestHelpers.h"
#include "../RenderTestHelpers.h"

#include <Candle/Platform/Platform.h>
#include <Candle/Render/Assets/StbImporter.h>
#include <Candle/Render/Assets/TextureProperties.h>

#include <array>
#include <cstddef>
#include <filesystem>
#include <span>
#include <string>
#include <utility>
#include <vector>

using namespace Candle;
using namespace Candle::Test;
using Candle::Test::Type::Unit;

namespace {

	std::vector<std::byte> ReadSource(const std::filesystem::path& path)
	{
		auto bytes = Platform::ReadFile(path);
		CDL_CHECK(bytes.has_value());
		return std::move(*bytes);
	}

	const TextureProperties& DiscoverOne(StbImporter& importer, const std::filesystem::path& path, std::vector<ImportedAssetDesc>& descs)
	{
		const std::vector<std::byte> bytes = ReadSource(path);
		auto discovered = importer.Discover({ .Path = path, .Bytes = bytes });
		CDL_CHECK_MSG(discovered.has_value(), discovered.error().Message);
		descs = std::move(*discovered);

		CDL_CHECK_EQ(descs.size(), 1u);
		const auto* properties = dynamic_cast<const TextureProperties*>(descs.front().DefaultProperties.Get());
		CDL_CHECK(properties != nullptr);
		return *properties;
	}

}

CDL_TEST_CASE(StbImporter, DiscoversOneColourTextureInAFile, Unit)
{
	TempDirectory dir;
	StbImporter importer;
	std::vector<ImportedAssetDesc> descs;

	const TextureProperties& properties = DiscoverOne(importer, WritePNG(dir, "Brick.png", { 1, 1 }, std::array<Texel, 1>{ kRed }), descs);

	CDL_EXPECT_EQ(descs.front().Type, AssetType::Texture);
	CDL_EXPECT(descs.front().SubPath.empty());
	CDL_EXPECT_EQ(properties.Usage, TextureUsage::Color);
	CDL_EXPECT_EQ(properties.ColorSpace, TextureColorSpace::Srgb);
}

// A normal map holds directions, not colours, so sampling it as sRGB would bend every one of them.
CDL_TEST_CASE(StbImporter, DiscoverTakesANormalMapAsLinearData, Unit)
{
	TempDirectory dir;
	StbImporter importer;
	std::vector<ImportedAssetDesc> descs;

	const TextureProperties& properties = DiscoverOne(importer, WritePNG(dir, "Brick_normal.png", { 1, 1 }, std::array<Texel, 1>{ kBlue }), descs);

	CDL_EXPECT_EQ(properties.Usage, TextureUsage::NormalMap);
	CDL_EXPECT_EQ(properties.ColorSpace, TextureColorSpace::Linear);
}

// An empty file still reaches the decoder, with no bytes; both it and garbage must fail there.
CDL_TEST_CASE(StbImporter, CookingAFileItCannotDecodeIsAnErrorNamingIt, Unit)
{
	const std::string garbage = "not an image";
	StbImporter importer;
	const TextureProperties properties{};

	for (const auto& [name, bytes] : { std::pair{ "Garbage.png", std::as_bytes(std::span(garbage)) }, std::pair{ "Empty.png", std::span<const std::byte>{} } })
	{
		auto cooked = importer.Cook({ .Path = name, .Bytes = bytes }, "", properties);
		CDL_CHECK_MSG(!cooked.has_value(), name);
		CDL_EXPECT_MSG(cooked.error().Message.contains(name), cooked.error().Message);
	}
}
