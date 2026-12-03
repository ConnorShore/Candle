// TextureLoader on files StbImporter cooked: Load reads the cooked texture back, Create uploads it into a real TexturePool
// and BindlessTable, and Unload releases it. The loader can't exist without a pool, so even the Load tests are Gpu.
// Each test fails on any validation message.

#include "TestFramework.h"
#include "TestHelpers.h"
#include "../RenderTestHelpers.h"

#include <Candle/Platform/Platform.h>
#include <Candle/Render/Assets/StbImporter.h>
#include <Candle/Render/Assets/Texture.h>
#include <Candle/Render/Assets/TextureLoader.h>
#include <Candle/Render/Assets/TextureProperties.h>

#include <array>
#include <cstddef>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Candle;
using namespace Candle::Test;
using Candle::Test::Type::Gpu;

namespace {

	TextureProperties WithColorSpace(TextureColorSpace colorSpace)
	{
		TextureProperties properties;
		properties.ColorSpace = colorSpace;
		return properties;
	}

	// What import leaves for the loader
	std::vector<std::byte> CookFile(const std::filesystem::path& path, const TextureProperties& properties = WithColorSpace(TextureColorSpace::Linear))
	{
		auto source = Platform::ReadFile(path);
		CDL_CHECK(source.has_value());

		StbImporter importer;
		auto cooked = importer.Cook({ .Path = path, .Bytes = *source }, "", properties);
		CDL_CHECK_MSG(cooked.has_value(), cooked.error().Message);
		return std::move(*cooked);
	}

	ScopedPtr<LoadedAsset> Load(TextureLoader& loader, std::span<const std::byte> cooked)
	{
		auto loaded = loader.Load(1, cooked);
		CDL_CHECK_MSG(loaded.has_value(), loaded.error().Message);
		return std::move(*loaded);
	}

	const TextureLoadedAsset& AsLoadedTexture(const ScopedPtr<LoadedAsset>& loaded)
	{
		const auto* texture = dynamic_cast<const TextureLoadedAsset*>(loaded.Get());
		CDL_CHECK(texture != nullptr);
		return *texture;
	}

	// Load then Create, as AssetManager does
	ScopedPtr<Asset> LoadAndCreate(TextureLoader& loader, std::span<const std::byte> cooked, TextureProperties properties = {})
	{
		ScopedPtr<LoadedAsset> loaded = Load(loader, cooked);
		auto created = loader.Create(loaded.Get(), &properties, "Texture");
		CDL_CHECK_MSG(created.has_value(), created.error().Message);
		return std::move(*created);
	}

	Texture& AsTexture(const ScopedPtr<Asset>& asset)
	{
		return static_cast<Texture&>(*asset);
	}

	TextureProbe ProbeCentre(const Texture& texture)
	{
		return { .Texture = texture.GetGPUHandle(), .Sampler = SamplerType::PointClamp, .UV = { 0.5f, 0.5f } };
	}

}

// TexturePool only takes four bytes a texel, so an RGB file must come back with an opaque alpha added.
CDL_TEST_CASE(TextureLoader, LoadExpandsAnRgbFileToOpaqueRgba, Gpu)
{
	LoggerFixture logs(LogLevel::Warn, kRenderChannelMask);
	{
		TempDirectory dir;
		TestTextures gpu;
		TextureLoader loader(gpu.Pool);
		const std::array<Texel, 2> texels = { Texel{ 10, 20, 30, 0 }, Texel{ 40, 50, 60, 0 } };	// The PPM drops these alphas

		const ScopedPtr<LoadedAsset> loaded = Load(loader, CookFile(WritePPM(dir, "Pair.ppm", { 2, 1 }, texels)));

		const TextureLoadedAsset& texture = AsLoadedTexture(loaded);
		CDL_EXPECT(texture.Extent == glm::uvec2(2, 1));
		CDL_EXPECT_EQ(texture.Format, TextureFormat::Rgba8);
		CDL_EXPECT(ToTexels(texture.Data) == (std::vector<Texel>{ { 10, 20, 30, 255 }, { 40, 50, 60, 255 } }));
	}
	ExpectNoVulkanDebugMessages(logs);
}

// No flip on load: the file's top row comes first, which Triangle.slang's 1 - v relies on.
CDL_TEST_CASE(TextureLoader, LoadKeepsTheFilesRowOrder, Gpu)
{
	LoggerFixture logs(LogLevel::Warn, kRenderChannelMask);
	{
		TempDirectory dir;
		TestTextures gpu;
		TextureLoader loader(gpu.Pool);

		const ScopedPtr<LoadedAsset> loaded = Load(loader, CookFile(WritePNG(dir, "Column.png", { 1, 2 }, std::array{ kRed, kBlue })));

		const TextureLoadedAsset& texture = AsLoadedTexture(loaded);
		CDL_EXPECT(texture.Extent == glm::uvec2(1, 2));
		CDL_EXPECT(ToTexels(texture.Data) == (std::vector<Texel>{ kRed, kBlue }));
	}
	ExpectNoVulkanDebugMessages(logs);
}

// The colour space is a property, so the cooked texture carries it and the loader reads it back from there.
CDL_TEST_CASE(TextureLoader, LoadTakesTheColorSpaceTheFileWasCookedWith, Gpu)
{
	LoggerFixture logs(LogLevel::Warn, kRenderChannelMask);
	{
		TempDirectory dir;
		TestTextures gpu;
		TextureLoader loader(gpu.Pool);
		const std::filesystem::path path = WritePNG(dir, "White.png", { 1, 1 }, std::array<Texel, 1>{ kWhite });

		const ScopedPtr<LoadedAsset> srgb = Load(loader, CookFile(path, WithColorSpace(TextureColorSpace::Srgb)));
		const ScopedPtr<LoadedAsset> linear = Load(loader, CookFile(path, WithColorSpace(TextureColorSpace::Linear)));

		CDL_EXPECT_EQ(AsLoadedTexture(srgb).ColorSpace, TextureColorSpace::Srgb);
		CDL_EXPECT_EQ(AsLoadedTexture(linear).ColorSpace, TextureColorSpace::Linear);
	}
	ExpectNoVulkanDebugMessages(logs);
}

CDL_TEST_CASE(TextureLoader, LoadOfBytesThatArentACookedTextureFails, Gpu)
{
	LoggerFixture logs(LogLevel::Warn, kRenderChannelMask);
	{
		TestTextures gpu;
		TextureLoader loader(gpu.Pool);
		const std::string garbage = "not a texture";

		auto loaded = loader.Load(1, std::as_bytes(std::span(garbage)));

		CDL_CHECK_FALSE(loaded.has_value());
		CDL_EXPECT_EQ(loaded.error().Code, AssetLoadErrorCode::InvalidCookedData);
		CDL_EXPECT_EQ(LiveAllocations(gpu.Allocator), kDefaultTextureAllocations);
	}
	ExpectNoVulkanDebugMessages(logs);
}

CDL_TEST_CASE(TextureLoader, CreateUploadsTheTextureAndStoresItsHandle, Gpu)
{
	LoggerFixture logs(LogLevel::Warn, kRenderChannelMask);
	{
		TempDirectory dir;
		TestTextures gpu;
		TextureLoader loader(gpu.Pool);

		const ScopedPtr<Asset> asset = LoadAndCreate(loader, CookFile(WritePNG(dir, "White.png", { 1, 1 }, std::array<Texel, 1>{ kWhite })));

		CDL_EXPECT_EQ(asset->GetType(), AssetType::Texture);
		CDL_CHECK(AsTexture(asset).GetGPUHandle().IsValid());
		CDL_EXPECT(gpu.Pool.IsAlive(AsTexture(asset).GetGPUHandle()));

		RunReleaseFrame(gpu);
		CDL_EXPECT_EQ(LiveAllocations(gpu.Allocator), kDefaultTextureAllocations + 1u);	// The image, once the upload's staging is drained
	}
	ExpectNoVulkanDebugMessages(logs);
}

// The cooked file decides the extent, format and colour space; the usage comes from the asset's properties.
CDL_TEST_CASE(TextureLoader, CreateFillsInTheTextureDataFromTheCookedFile, Gpu)
{
	LoggerFixture logs(LogLevel::Warn, kRenderChannelMask);
	{
		TempDirectory dir;
		TestTextures gpu;
		TextureLoader loader(gpu.Pool);
		const std::array<Texel, 6> texels = { kRed, kGreen, kBlue, kWhite, kRed, kGreen };
		TextureProperties properties = WithColorSpace(TextureColorSpace::Linear);
		properties.Usage = TextureUsage::NormalMap;

		const ScopedPtr<Asset> asset = LoadAndCreate(loader, CookFile(WritePNG(dir, "Wide.png", { 3, 2 }, texels), properties), properties);

		const TextureData& data = AsTexture(asset).GetTextureData();
		CDL_EXPECT(data.Extent == glm::uvec2(3, 2));
		CDL_EXPECT_EQ(data.Format, TextureFormat::Rgba8);
		CDL_EXPECT_EQ(data.ColorSpace, TextureColorSpace::Linear);
		CDL_EXPECT_EQ(data.Usage, TextureUsage::NormalMap);
	}
	ExpectNoVulkanDebugMessages(logs);
}

// Create, not the pool's caller, publishes the texture, so a shader can only see it if it went to its own slot.
CDL_TEST_CASE(TextureLoader, CreatePublishesTheTextureAtItsSlotOfTheBindlessTable, Gpu)
{
	SkipUnlessCompiled(kBindlessFixturePath);

	LoggerFixture logs(LogLevel::Warn, kRenderChannelMask);
	{
		TempDirectory dir;
		TestTextures gpu;
		TextureLoader loader(gpu.Pool);
		const ScopedPtr<Asset> red = LoadAndCreate(loader, CookFile(WritePNG(dir, "Red.png", { 1, 1 }, std::array<Texel, 1>{ kRed })));
		const ScopedPtr<Asset> green = LoadAndCreate(loader, CookFile(WritePNG(dir, "Green.png", { 1, 1 }, std::array<Texel, 1>{ kGreen })));

		const std::vector<Texel> sampled = SampleTextures(gpu, std::array{ ProbeCentre(AsTexture(red)), ProbeCentre(AsTexture(green)) });

		CDL_CHECK_EQ(sampled.size(), 2u);
		ExpectTexelNear(sampled[0], kRed, "red", 0);
		ExpectTexelNear(sampled[1], kGreen, "green", 0);
	}
	ExpectNoVulkanDebugMessages(logs);
}

// The file carries no colour space, so the cooked one decides it: sRGB 188 samples as linear ~128.
CDL_TEST_CASE(TextureLoader, CreateSamplesInTheColorSpaceTheFileWasCookedWith, Gpu)
{
	SkipUnlessCompiled(kBindlessFixturePath);

	LoggerFixture logs(LogLevel::Warn, kRenderChannelMask);
	{
		TempDirectory dir;
		TestTextures gpu;
		TextureLoader loader(gpu.Pool);
		const std::filesystem::path path = WritePNG(dir, "Grey.png", { 1, 1 }, std::array<Texel, 1>{ Texel{ 188, 188, 188, 255 } });
		const ScopedPtr<Asset> srgb = LoadAndCreate(loader, CookFile(path, WithColorSpace(TextureColorSpace::Srgb)));
		const ScopedPtr<Asset> linear = LoadAndCreate(loader, CookFile(path, WithColorSpace(TextureColorSpace::Linear)));

		const std::vector<Texel> sampled = SampleTextures(gpu, std::array{ ProbeCentre(AsTexture(srgb)), ProbeCentre(AsTexture(linear)) });

		CDL_CHECK_EQ(sampled.size(), 2u);
		ExpectTexelNear(sampled[0], Texel{ 128, 128, 128, 255 }, "sRGB");
		ExpectTexelNear(sampled[1], Texel{ 188, 188, 188, 255 }, "linear");
	}
	ExpectNoVulkanDebugMessages(logs);
}

// The handle is cleared at once; the image goes when the frame that carried the release retires.
CDL_TEST_CASE(TextureLoader, UnloadReleasesTheTextureAndClearsItsHandle, Gpu)
{
	LoggerFixture logs(LogLevel::Warn, kRenderChannelMask);
	{
		TempDirectory dir;
		TestTextures gpu;
		TextureLoader loader(gpu.Pool);
		const ScopedPtr<Asset> asset = LoadAndCreate(loader, CookFile(WritePNG(dir, "White.png", { 1, 1 }, std::array<Texel, 1>{ kWhite })));
		const GPUTextureHandle texture = AsTexture(asset).GetGPUHandle();

		loader.Unload(*asset);

		CDL_EXPECT_FALSE(AsTexture(asset).GetGPUHandle().IsValid());
		CDL_EXPECT_FALSE(gpu.Pool.IsAlive(texture));

		RunReleaseFrame(gpu);
		CDL_EXPECT_EQ(LiveAllocations(gpu.Allocator), kDefaultTextureAllocations);
	}
	ExpectNoVulkanDebugMessages(logs);
}
