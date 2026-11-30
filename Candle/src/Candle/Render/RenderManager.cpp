#include "cdlpch.h"
#include "RenderManager.h"
#include "Pipelines/ShaderLoader.h"
#include "Pipelines/Shader.h"
#include "FramePacket.h"
#include "RenderConstants.h"
#include "ErrorHandler.h"

#include "Candle/Platform/Window.h"
#include "Candle/Core/Time.h"
#include "Candle/Core/Profiler.h"
#include "Candle/Core/Job/JobSystem.h"
#include "Candle/Core/Memory/ScopedPtr.h"
#include "Candle/Platform/Platform.h"
#include "Candle/Asset/AssetManager.h"
#include "Candle/Render/FramePump.h"

#include "Candle/Render/Assets/MeshAssetHandler.h"
#include "Candle/Render/Assets/TextureHandler.h"
#include "Candle/Render/Assets/StbImporter.h"
#include "Candle/Render/ShaderInterop/FrameData.h"

namespace Candle {

	namespace {

		// A float time steps ~0.24 ms at an hour; wrapping keeps shader animation smooth for one jump per period
		constexpr double kShaderTimeWrapSeconds = 3600.0;

		RenderInstanceSpecification CreateRenderInstanceSpec(const RenderSpecification& renderSpec, const ApplicationInfo& appInfo)
		{
			return {
				.VulkanVersion = renderSpec.VulkanVersion,
				.ValidationSpec = renderSpec.ValidationSpec,
				.ApplicationName = appInfo.Name,
				.ApplicationVersion = appInfo.Version
			};
		}

	}

	RenderManager::RenderManager(const RenderSpecification& renderSpec, const ApplicationInfo& appInfo, const std::filesystem::path& engineAssetDir,
		const std::filesystem::path& savedDir, Window& window, JobSystem& jobSystem)
		: m_Specification(renderSpec)
		, m_RenderInstance(CreateRenderInstanceSpec(renderSpec, appInfo))
		, m_RenderDevice(m_RenderInstance, m_Specification)
		, m_SwapChain(m_RenderInstance, m_RenderDevice, window, renderSpec.EnableVSync)
		, m_GPUAllocator({ renderSpec.VulkanVersion, &m_RenderDevice, &m_RenderInstance })
		, m_GPUUploader(m_RenderDevice, m_GPUAllocator)
		, m_BindlessTable(m_RenderDevice)
		, m_GeometryPool(m_GPUAllocator, m_GPUUploader, m_ResourceRegistry)
		, m_TexturePool(m_GPUAllocator, m_GPUUploader, m_ResourceRegistry, m_BindlessTable)
		, m_Renderer(m_RenderDevice, m_GeometryPool, m_TexturePool, m_BindlessTable, m_GPUAllocator, {
			.TargetFormat = m_SwapChain.GetSurfaceFormat().format,
			.ShaderDirectory = engineAssetDir / "shaders/bin",
			.PipelineCacheDirectory = savedDir / "pipelines",
			.RenderToSwapChain = renderSpec.RenderToSwapChain })
		, m_FrameGraphCapture(m_TexturePool, m_Renderer.GetTargetFormat())
		, m_CommandPoolManager(m_RenderDevice, jobSystem.GetNumWorkers())
		, m_RenderThread({
			.Name = "Candle-RenderThread",
			.Priority = ThreadPriority::High,
			.OnException = [this](const std::exception& e, const std::string& threadName) {
				if (dynamic_cast<const vk::DeviceLostError*>(&e) && m_RenderDevice.HasDeviceFault())
					ErrorHandler::CheckDeviceFault(m_RenderDevice.GetDevice());
			} })
	{
		CreateFrameContexts();
	}

	RenderManager::~RenderManager()
	{
		JoinRenderThread();

		// Members are destroyed after this body returns, and the GPU may still be using them
		m_RenderDevice.WaitIdle();
	}

	void RenderManager::SpawnRenderThread()
	{
		auto threadFunc = [this](std::stop_token stoken) {
			while (!stoken.stop_requested()) {
				// Timed here rather than inside, so every early return in RenderThreadMain still completes the frame's stats
				Timer frameTimer;
				RenderStats stats;

				RenderThreadMain(stats);

				// Update the render stats for this frame
				stats.Timings.TotalMs = static_cast<float>(frameTimer.ElapsedMilliseconds());
				stats.FrameArena = m_FrameArenaStats;
				m_CompletedRenderStats = std::move(stats);

				CDL_PROFILE_FRAME_NAMED("RenderFrame");
			}
			CDL_CORE_INFO(LogChannel::Render, "Render Thread Ending");
		};

		m_RenderThread.Start(threadFunc);
	}

	void RenderManager::JoinRenderThread()
	{
		// If render thread already joined, don't try to join again
		if (!m_RenderThread.IsJoinable())
			return;
		
		m_RenderThread.RequestStop();
		CDL_CORE_INFO(LogChannel::Render, "Render Thread Join Requested");

		// The main thread has stopped submitting packets, so wake the render thread if it is waiting for one
		m_FramePump.Close();

		m_RenderThread.Join();
		CDL_CORE_INFO(LogChannel::Render, "Render Thread Joined");

		// After the join, so no frame can be submitted once the wait returns
		m_RenderDevice.WaitIdle();
	}

	void RenderManager::RegisterAssetHandlers(AssetManager& assetManager)
	{
		//assetManager.RegisterAssetHandler(ScopedPtr<MeshAssetHandler>::Create(m_GeometryPool));
		//assetManager.RegisterAssetHandler(ScopedPtr<TextureHandler>::Create(m_TexturePool));
		assetManager.RegisterImporter(ScopedPtr<StbImporter>::Create());
	}

	FramePacket& RenderManager::BeginFramePacket()
	{
		CDL_CORE_ASSERT(Platform::IsMainThread(), "RenderManager::BeginFramePacket() must be called from the main thread.");

		FramePacket& packet = m_FramePump.AquireForWriting();
		m_LatestRenderStats = packet.RenderStats;
		m_GPUUploader.FreeCompletedStagingBuffers();
		m_ResourceRegistry.ReturnRecycledSlotsToPools(packet);
		m_ResourceRegistry.MoveReleasedSlotsIntoPacket(packet);
		m_FrameGraphCapture.ExchangeWithPacket(packet);
		return packet;
	}

	void RenderManager::SubmitFramePacket(FramePacket& packet)
	{
		CDL_CORE_ASSERT(Platform::IsMainThread(), "RenderManager::SubmitFramePacket() must be called from the main thread.");
		m_FramePump.Submit(packet);
	}

	GPUTextureHandle RenderManager::CreateOutputTarget(glm::uvec2 extent)
	{
		CDL_CORE_ASSERT(Platform::IsMainThread(), "RenderManager::CreateOutputTarget() must be called from the main thread.");
		return m_TexturePool.CreateRenderTarget({
			.Extent = extent,
			.Format = m_Renderer.GetTargetFormat(),
			.DebugName = std::format("Output Target {}x{}", extent.x, extent.y) });
	}

	GPUResourceStats RenderManager::CaptureResourceStats() const
	{
		CDL_PROFILE_SCOPE("RenderManager::CaptureResourceStats");

		CDL_CORE_ASSERT(Platform::IsMainThread(), "RenderManager::CaptureResourceStats() must be called from the main thread.");

		// Completed first: read second, the GPU could overtake the submitted value and the lag would underflow
		const uint64_t completedValue = m_RenderDevice.GetCompletedTimelineValue(QueueType::Graphics);
		const uint64_t submittedValue = m_RenderDevice.GetLastSubmittedTimelineValue(QueueType::Graphics);

		return {
			.GeometryPoolStats = m_GeometryPool.CapturePoolStats(),
			.TexturePoolStats = m_TexturePool.CapturePoolStats(),
			.AllocatorStats = m_GPUAllocator.CaptureStats(),
			.UploaderStats = m_GPUUploader.GetStats(),
			.GraphicsTimelineLag = submittedValue >= completedValue ? submittedValue - completedValue : 0
		};
	}

	void RenderManager::RenderThreadMain(RenderStats& stats)
	{
		CDL_PROFILE_SCOPE("RenderManager::RenderThreadMain");

		// A minimized surface reports a zero extent, and a swapchain can't be created at that size
		Timer pumpWaitTimer;
		FramePacket* packet = m_FramePump.AquireForReading();
		stats.Timings.PumpWaitMs = static_cast<float>(pumpWaitTimer.ElapsedMilliseconds());
		if (!packet)
			return;	// Closed by JoinRenderThread

		// Cleared up front, so a frame that returns early draws nothing and doesn't hand back the last snapshot this packet carried
		packet->FrameGraphSnapshot.Captured = false;

		CDL_PROFILE_SCOPE_METADATA(packet->FrameIndex);
		m_GPUAllocator.UpdateFrameCount(packet->FrameIndex);

		// A minimized surface reports a zero extent, and a swapchain can't be created at that size
		glm::uvec2 surfaceSize = packet->SurfaceSize;
		if (packet->Minimized || surfaceSize.x == 0 || surfaceSize.y == 0)
		{
			RetireAndReleasePacket(*packet, m_RenderDevice.Submit(QueueType::Graphics, {}));
			return;
		}

		// Wait for a frame slot → acquire → Renderer::Render → submit → present
		FrameContext& frameContext = m_FrameContexts[m_FrameIndex];

		// Once the GPU reaches the slot's retire value, its command pools and acquire semaphore are free to reuse
		m_RenderDevice.WaitFor(QueueType::Graphics, frameContext.RetireValue);

		frameContext.FrameArena.Reset();
		frameContext.CommandPool.reset();

		m_CommandPoolManager.BeginFrame(m_FrameIndex);

		// Rebuild before acquiring: an image acquired and then abandoned leaves its acquire semaphore signaled
		if (!m_SwapChain.IsValid(surfaceSize))
			RecreateResources(surfaceSize);

		// Acquire the next image from the swapchain; out of date signals nothing, so returning leaves the semaphore reusable
		auto [result, imageIndex] = m_SwapChain.AquireNextImage(m_FrameIndex);
		if (result == vk::Result::eErrorOutOfDateKHR)
		{
			RecreateResources(surfaceSize);

			// Nothing drew the packet, but its releases must still retire; an empty submit orders after all earlier work
			RetireAndReleasePacket(*packet, m_RenderDevice.Submit(QueueType::Graphics, {}));
			return;
		}
		else if (result != vk::Result::eSuccess && result != vk::Result::eSuboptimalKHR)
		{
			// Error codes already threw inside acquireNextImage, and eTimeout or eNotReady can't happen with no timeout
			CDL_CORE_PANIC(LogChannel::Render, "Failed to acquire swap chain image: {}", vk::to_string(result));
		}

		// Copy the packet's frame data and transform data into the GPU buffers for this frame context, so shaders can read them by address
		// Write the transform data into the frame's TransformData buffer, if any
		std::span<const glm::mat4> transforms = packet->TransformData;
		if (transforms.size() > kMaxTransforms)
		{
			// Checked in every config, since the write below would run past the end of the buffer
			CDL_CORE_ASSERT(false, "FramePacket has more transforms than kMaxTransforms");
			transforms = transforms.first(kMaxTransforms);
		}

		if (!transforms.empty())
			frameContext.TransformData = frameContext.FrameArena.Push(std::as_bytes(transforms));

		// Safe to overwrite: RenderManager waited on this slot's RetireValue, and vkQueueSubmit makes host writes visible to the GPU
		const GPU::FrameData frameData{
			.ViewProjection = packet->RenderView.Projection * packet->RenderView.View,
			.TransformData = frameContext.TransformData.Address,
			.TransformCount = static_cast<uint32_t>(transforms.size()),
			.Time = static_cast<float>(std::fmod(packet->Time, kShaderTimeWrapSeconds))
		};
		frameContext.FrameData = frameContext.FrameArena.Push(std::as_bytes(std::span(&frameData, 1)));

		// Record command buffers for rendering
		m_Renderer.Render(*packet, frameContext, m_SwapChain.GetImage(imageIndex));

		// Flush the used range of the frame arena before submit, for non-coherent memory
		frameContext.FrameArena.Flush();

		// Every module has pushed by the time Render returns
		m_FrameArenaStats = frameContext.FrameArena.GetStats();
		for (const FrameContext& slot : m_FrameContexts)
			m_FrameArenaStats.PeakBytes = std::max(m_FrameArenaStats.PeakBytes, slot.FrameArena.GetStats().PeakBytes);

		// Capture the frame graph if requested by the main thread, which will be read back on the main thread after this frame is presented
		if (packet->FrameGraphCapture.Snapshot)
		{
			m_Renderer.CaptureFrameGraph(packet->FrameGraphSnapshot);
			packet->FrameGraphSnapshot.FrameIndex = packet->FrameIndex;
			packet->FrameGraphSnapshot.Captured = true;
		}

		// Submit the command buffer to the graphics queue, waiting on the acquire semaphore and signaling the present semaphore
		vk::CommandBufferSubmitInfo commandBufferInfo{ .commandBuffer = *frameContext.CommandBuffer };
		vk::SemaphoreSubmitInfo acquireWait = m_SwapChain.GetAcquireWait(m_FrameIndex);
		vk::SemaphoreSubmitInfo presentSignal = m_SwapChain.GetPresentSignal(imageIndex);
		frameContext.RetireValue = m_RenderDevice.Submit(QueueType::Graphics, {
			.CommandBuffers = { &commandBufferInfo, 1 },
			.Waits = { &acquireWait, 1 },
			.Signals = { &presentSignal, 1 } });

		// The packet's releases retire with the submit that recorded it, which covers every earlier packet too
		RetireAndReleasePacket(*packet, frameContext.RetireValue);

		// Present the image on the swapchain
		result = m_SwapChain.Present(imageIndex);
		if (result == vk::Result::eSuboptimalKHR || result == vk::Result::eErrorOutOfDateKHR)
		{
			RecreateResources(surfaceSize);
			return;
		}
		else
			CDL_CORE_ASSERT(result == vk::Result::eSuccess, "Should be no other codes than eSuccess");

		m_FrameIndex = (m_FrameIndex + 1) % kMaxFramesInFlight;
	}

	void RenderManager::RetireAndReleasePacket(FramePacket& packet, uint64_t retireValue)
	{
		m_ResourceRegistry.RetireReleasedSlots(packet, retireValue);
		m_ResourceRegistry.FreeRetiredSlots(m_RenderDevice.GetCompletedTimelineValue(QueueType::Graphics), packet);

		// The previous frame's, since this one has yet to present; every path through RenderThreadMain releases through here
		packet.RenderStats = m_CompletedRenderStats;

		// The main thread can write into it again
		m_FramePump.Release(packet);
	}

	void RenderManager::CreateFrameContexts()
	{
		vk::raii::Device& device = m_RenderDevice.GetDevice();
		vk::CommandPoolCreateInfo poolInfo{ .queueFamilyIndex = m_RenderDevice.GetQueueFamily(QueueType::Graphics) };

		for (uint32_t i = 0; i < kMaxFramesInFlight; ++i)
		{
			FrameContext& frameContext = m_FrameContexts[i];
			frameContext.CommandPool = vk::raii::CommandPool(device, poolInfo);
			m_RenderDevice.SetDebugName(*frameContext.CommandPool, std::format("Command Pool [frame {}]", i));

			vk::CommandBufferAllocateInfo allocInfo{
				.commandPool = *frameContext.CommandPool,
				.level = vk::CommandBufferLevel::ePrimary,
				.commandBufferCount = 1
			};
			frameContext.CommandBuffer = std::move(vk::raii::CommandBuffers(device, allocInfo).front());
			m_RenderDevice.SetDebugName(*frameContext.CommandBuffer, std::format("Command Buffer [frame {}]", i));

			// Written by the CPU every frame and read once per draw, so host-visible rather than staged into device memory
			frameContext.FrameArena = GPUArenaAllocator(m_GPUAllocator, kFrameDataArenaCapacity, std::format("FrameDataArena [frame {}]", i));
		}
	}

	void RenderManager::RecreateResources(const glm::uvec2& surfaceExtent)
	{
		// The one idle outside shutdown: resizes are rare, and the old swapchain's presents have no fence to wait on instead
		m_RenderDevice.WaitIdle();

		// The reported extent, not Window::GetSize(): Window is main thread only, and this will run on the render thread
		m_SwapChain.Recreate(surfaceExtent);
	}

}