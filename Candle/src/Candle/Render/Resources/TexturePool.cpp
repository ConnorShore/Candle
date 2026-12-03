#include "cdlpch.h"
#include "TexturePool.h"
#include "Candle/Render/Vulkan/GPUAllocator.h"
#include "Candle/Render/Resources/GPUUploader.h"
#include "Candle/Render/Resources/GPUResourceRegistry.h"
#include "Candle/Render/Vulkan/BindlessTable.h"

#include "Candle/Render/Vulkan/VulkanUtils.h"
#include "Candle/Platform/Platform.h"

namespace Candle {

	namespace {

		using DefaultTexel = std::array<std::byte, 4>;	// One linear RGBA8 texel, so its bytes are exactly what a shader samples

		// A slot is its bindless index, and the frame graph owns the binding's tail. Capping the pool rather than the live
		// count, since released slots still waiting to retire take up indices too.
		constexpr uint32_t kMaxPoolTextures = kMaxTextures - kMaxFrameGraphTextures;

		constexpr vk::PipelineStageFlags2 kSampledStages = vk::PipelineStageFlagBits2::eVertexShader
			| vk::PipelineStageFlagBits2::eComputeShader | vk::PipelineStageFlagBits2::eFragmentShader;

		constexpr DefaultTexel GetDefaultTexel(DefaultTexture texture)
		{
			switch (texture)
			{
			case DefaultTexture::Error: return { std::byte{ 255 }, std::byte{ 0 }, std::byte{ 255 }, std::byte{ 255 } };	// No real texture is flat magenta
			default: break;
			}
			std::unreachable();	// Not constexpr, so a DefaultTexture with no case fails kDefaultTexels' constant evaluation
		}

		// Indexed by DefaultTexture, and built from the switch so the order cannot drift from the enum
		constexpr auto kDefaultTexels = [] {
			std::array<DefaultTexel, static_cast<size_t>(DefaultTexture::Count)> texels{};
			for (size_t i = 0; i < texels.size(); ++i)
				texels[i] = GetDefaultTexel(static_cast<DefaultTexture>(i));
			return texels;
			}();
	}

	TexturePool::TexturePool(GPUAllocator& allocator, GPUUploader& uploader, GPUResourceRegistry& registry, BindlessTable& bindlessTable)
		: m_Allocator(allocator), m_Uploader(uploader), m_BindlessTable(bindlessTable), m_Textures(registry, kMaxPoolTextures)
	{
		for (size_t i = 0; i < kDefaultTexels.size(); ++i)
		{
			m_DefaultTextures[i] = CreateTexture({
				.Data = kDefaultTexels[i], .Extent = { 1, 1 }, .Format = TextureFormat::Rgba8, .ColorSpace = TextureColorSpace::Linear,
				.DebugName = std::format("Default Texture {}", i) });

			// A fresh pool hands out slots in order, which is what makes each default's bindless index its enum value
			CDL_CORE_ASSERT(m_DefaultTextures[i].Index == i, "Default textures must occupy the pool's first slots");
		}
	}

	GPUTextureHandle TexturePool::CreateTexture(TextureCreateSpec spec)
	{
		CDL_PROFILE_SCOPE("TexturePool::CreateTexture");
		CDL_PROFILE_SCOPE_TEXT(spec.DebugName.c_str());

		CDL_CORE_ASSERT(Platform::IsMainThread(), "TexturePool textures are created on the main thread");
		CDL_CORE_ASSERT(spec.Extent.x > 0 && spec.Extent.y > 0, "A texture must have an area > 0");
		CDL_CORE_ASSERT(spec.Data.size_bytes() == static_cast<size_t>(spec.Extent.x) * spec.Extent.y * BytesPerTexel(spec.Format),
			"Texture data must be Extent.x * Extent.y tightly packed texels of its format");

		GPUImage image = m_Allocator.CreateImage(GPUImageSpec{
			.Extent = spec.Extent,
			.Format = ToVulkanFormat(spec.Format, spec.ColorSpace),
			.DebugName = spec.DebugName
		});

		ImageUploadSpec uploadSpec{
			.Data = spec.Data,
			.Destination = image.GetImage(),
			.DestinationLayout = vk::ImageLayout::eShaderReadOnlyOptimal,
			.Extent = spec.Extent
		};

		m_Uploader.UploadImage(uploadSpec, kSampledStages, vk::AccessFlagBits2::eShaderSampledRead);

		vk::ImageView view = image.GetImageView();
		GPUTextureHandle handle = m_Textures.Insert(TextureEntry{ .Image = std::move(image) });
		StoreDebugName(handle, std::move(spec.DebugName));

		// Published here so no texture can be handed out before a shader can sample it
		m_BindlessTable.WriteTexture(handle.Index, view);
		return handle;
	}

	GPUTextureHandle TexturePool::CreateRenderTarget(RenderTargetCreateSpec spec)
	{
		CDL_CORE_ASSERT(spec.Extent.x > 0 && spec.Extent.y > 0, "A render target must have an area > 0");

		GPUImage image = m_Allocator.CreateImage(GPUImageSpec{
			.Extent = spec.Extent,
			.Format = spec.Format,
			.Usage = spec.Usage,
			.DebugName = spec.DebugName
		});

		// A storage image has to be in General for its writes, so it's sampled there too rather than moving every frame
		const bool isStorage = static_cast<bool>(spec.Usage & vk::ImageUsageFlagBits::eStorage);
		const vk::ImageLayout sampledLayout = isStorage ? vk::ImageLayout::eGeneral : vk::ImageLayout::eShaderReadOnlyOptimal;

		// Nothing to upload, but the frame graph imports every pool texture as already in its sampled layout
		m_Uploader.TransitionImage(image.GetImage(), sampledLayout, kSampledStages, vk::AccessFlagBits2::eShaderSampledRead);

		vk::ImageView view = image.GetImageView();
		GPUTextureHandle handle = m_Textures.Insert(TextureEntry{ .Image = std::move(image), .SampledLayout = sampledLayout });
		StoreDebugName(handle, std::move(spec.DebugName));

		if (spec.Usage & vk::ImageUsageFlagBits::eSampled)
			m_BindlessTable.WriteTexture(handle.Index, view, sampledLayout);
		if (isStorage)
			m_BindlessTable.WriteStorageImage(handle.Index, view);
		return handle;
	}

	void TexturePool::ReleaseTexture(GPUTextureHandle handle)
	{
		// Failed lookups resolve to them and shaders may index them as constants, so they outlive every other texture
		const bool isDefault = handle.Index < static_cast<uint32_t>(DefaultTexture::Count);
		CDL_CORE_ASSERT(!isDefault, "Default textures are never released");
		if (isDefault)
			return;

		m_Textures.Release(handle);
	}

	bool TexturePool::IsAlive(GPUTextureHandle handle) const
	{
		return m_Textures.IsAlive(handle);
	}

	TextureInfo TexturePool::GetTextureInfo(GPUTextureHandle handle) const
	{
		// Not IsAlive: that is the main thread's view, and the render thread may still draw a texture released after its packet
		const TextureEntry* entry = m_Textures.TryGet(handle);
		CDL_CORE_ASSERT(entry || !handle.IsValid(), "GetTextureInfo was given a stale texture handle");
		if (!entry)
		{
			handle = GetDefaultTexture(DefaultTexture::Error);
			entry = &m_Textures.Get(handle);
		}

		return TextureInfo{
			.Index = handle.Index,
			.ImageView = entry->Image.GetImageView(),
			.Image = entry->Image.GetImage(),
			.Desc = entry->Image.GetDesc(),
			.SizeBytes = entry->Image.GetSizeBytes(),
			.SampledLayout = entry->SampledLayout
		};
	}

	TexturePoolStats TexturePool::CaptureStats() const
	{
		CDL_CORE_ASSERT(Platform::IsMainThread(), "TexturePool::CaptureStats must be called on the main thread");

		const std::vector<GPUTextureHandle> liveHandles = m_Textures.GetLiveHandles();

		std::vector<TextureStats> activeTextures;
		activeTextures.reserve(liveHandles.size());
		for (const GPUTextureHandle& handle : liveHandles)
		{
			const TextureInfo info = GetTextureInfo(handle);
			activeTextures.push_back(TextureStats{
				.Handle = handle,
				.DebugName = m_DebugNames[handle.Index],
				.SizeBytes = info.SizeBytes,
				.Extent = info.Desc.Extent,
				.MipLevels = info.Desc.MipLevels,
				.Format = info.Desc.Format,
				.Usage = info.Desc.Usage });
		}

		return TexturePoolStats{
			.PoolStats = m_Textures.CaptureStats(),
			.ActiveTextures = std::move(activeTextures) };
	}

	void TexturePool::StoreDebugName(GPUTextureHandle handle, std::string name)
	{
		// Slots are handed out from the bottom, so this grows with the pool's high-water mark rather than its capacity
		if (handle.Index >= m_DebugNames.size())
			m_DebugNames.resize(handle.Index + 1);

		m_DebugNames[handle.Index] = std::move(name);
	}

}