// Texture before TextureLoader has created it: its type, its properties type, and no GPU texture yet.

#include "TestFramework.h"

#include <Candle/Asset/AssetProperties.h>
#include <Candle/Render/Assets/Texture.h>
#include <Candle/Render/Assets/TextureData.h>

using namespace Candle;
using Candle::Test::Type::Unit;

CDL_STATIC_ASSERT(IsAsset<Texture>);
CDL_STATIC_ASSERT(IsCookableAsset<Texture>);

CDL_TEST_CASE(Texture, IsATextureAssetWithoutAGPUTexture, Unit)
{
	const Texture texture{};

	CDL_EXPECT_EQ(Texture::kType, AssetType::Texture);
	CDL_EXPECT_EQ(texture.GetType(), AssetType::Texture);
	CDL_EXPECT_FALSE(texture.GetGPUHandle().IsValid());
}

// TexturePool sizes the data it accepts from this, so a wrong entry fails its assert on every texture of that format.
CDL_TEST_CASE(TextureData, BytesPerTexelCountsEachFormatsChannels, Unit)
{
	CDL_EXPECT_EQ(BytesPerTexel(TextureFormat::Rgba8), 4u);
	CDL_EXPECT_EQ(BytesPerTexel(TextureFormat::Rg8), 2u);
	CDL_EXPECT_EQ(BytesPerTexel(TextureFormat::R8), 1u);
}
