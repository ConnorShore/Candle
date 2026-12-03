#include "cdlpch.h"
#include "Application.h"

#include "Candle/Render/RenderManager.h"
#include "Candle/Render/FramePacket.h"

#include "Candle/Platform/Platform.h"

#include "Candle/Debug/DebugUIManager.h"

// Temporary, until we have a better way to register asset handlers //
#include "Candle/Render/Assets/MeshAsset.h"
#include "Candle/Render/Assets/Texture.h"
#include <glm/gtc/matrix_transform.hpp>
//


namespace Candle {

	namespace {

		// Resolved once, so nothing downstream depends on the working directory
		ApplicationSpecification ResolveDirectories(ApplicationSpecification spec)
		{
			const std::filesystem::path exeDir = Platform::GetExecutableDirectory();
			if (spec.EngineAssetDir.is_relative())
				spec.EngineAssetDir = exeDir / spec.EngineAssetDir;
			if (spec.ProjectAssetDir.is_relative())
				spec.ProjectAssetDir = exeDir / spec.ProjectAssetDir;
			if (spec.SavedDir.is_relative())
				spec.SavedDir = exeDir / spec.SavedDir;
			return spec;
		}

	}

	Application::PlatformScope::PlatformScope() { Platform::Init(); }
	Application::PlatformScope::~PlatformScope() { Platform::Shutdown(); }

	Application::LoggerScope::LoggerScope(const LoggerSpecification& spec) 
	{ 
		MainThreadSink = &Logger::AddSink(ScopedPtr<MainThreadLogSink>::Create(1024));

		Logger::Init(spec); 
	}
	Application::LoggerScope::~LoggerScope() { Logger::Shutdown(); }

	Application::WindowingScope::WindowingScope(bool enabled) : Enabled(enabled)
	{
		if (!Enabled)
			return;

		auto result = Platform::InitWindowing();
		if (!result)
			CDL_CORE_PANIC(LogChannel::Window, "Failed to initialize windowing: {}", result.error());
	}
	Application::WindowingScope::~WindowingScope() { if (Enabled) Platform::ShutdownWindowing(); }

	Application::Application(const ApplicationSpecification& appSpecs)
		: m_Specification(ResolveDirectories(appSpecs))
		, m_LoggerScope(m_Specification.LoggerSpec)
		, m_WindowingScope(!m_Specification.Headless)
		, m_Window(m_Specification.Headless ? ScopedPtr<Window>() : ScopedPtr<Window>::Create(m_Specification.WindowSpec))
		, m_ConsoleManager()
		, m_DebugDrawManager(m_ConsoleManager)
		, m_RenderManager(m_Specification.Headless ? ScopedPtr<RenderManager>() : ScopedPtr<RenderManager>::Create(m_Specification.RenderSpec, m_Specification.AppInfo, m_Specification.EngineAssetDir, m_Specification.SavedDir, *m_Window, m_JobSystem))
		, m_GuiSystem(m_Specification.Headless ? ScopedPtr<GuiSystem>() : ScopedPtr<GuiSystem>::Create(*m_Window, m_RenderManager->GetTexturePool()))
		, m_DebugUIManager(m_Specification.Headless ? ScopedPtr<DebugUIManager>() : ScopedPtr<DebugUIManager>::Create(m_ConsoleManager, *m_LoggerScope.MainThreadSink,
			m_RenderManager->GetTexturePool(), m_RenderManager->GetFrameGraphCapture()))
		, m_RenderContext(m_RenderManager.Get(), m_Specification.RenderSpec.RenderToSwapChain, { m_Specification.WindowSpec.Width, m_Specification.WindowSpec.Height })
		, m_AssetManager({ m_Specification.EngineAssetDir, m_JobSystem })
	{
		CDL_CORE_INFO(LogChannel::Application, "Application created: {}", m_Specification.AppInfo.Name);
		Platform::SetCurrentThreadName("Candle-MainThread");

		// Register asset handlers for various subsystems
		if (m_RenderManager)
			m_RenderManager->RegisterAssetHandlers(m_AssetManager);

		m_JobSystem.Start();
	}

	Application::~Application()
	{
		CDL_CORE_INFO(LogChannel::Application, "Application destroyed: {}", m_Specification.AppInfo.Name);
	}

	void Application::Run()
	{
		// Call the application init callback
		OnInit({ m_AssetManager, m_ActiveWorld });

		// Spawn the render thread if we have a render manager
		if (m_RenderManager)
			m_RenderManager->SpawnRenderThread();

		Tick startTick = Platform::GetTick();

		while (!IsQuitRequested())
		{
			CDL_PROFILE_SCOPE("Application::Run");
			ThreadFrameTimings mainTimings;

			// Process events
			HandlePlatformEvents();

			// Moves inside the fixed-step tick loop once there is one, so each tick consumes the edges exactly once
			InputSnapshot inputSnapshot = m_InputSystem.CaptureSnapshot();

			// Dispatch the logger's main thread sink
			if (m_LoggerScope.MainThreadSink)
				m_LoggerScope.MainThreadSink->Dispatch();

			// Call the GUI system to start a new frame
			if (!m_Specification.Headless)
				m_GuiSystem->StartFrame();

			// Call the application update callback
			ApplicationContext appContext{ m_AssetManager, m_ActiveWorld };
			UpdateContext updateContext{ appContext, m_FrameStats.DeltaTime, inputSnapshot, m_RenderContext };
			OnUpdate(updateContext);

			// TODO: Implement game logic //

			// Update the asset manager
			// TODO NOW: See if better place to call this
			m_AssetManager.Update();

			if (!m_Specification.Headless)
			{
				// Capture the render stats from the last completed frame
				RenderStats renderStats = m_RenderManager->GetRenderStats();
				GPUResourceStats resourceStats = m_RenderManager->CaptureResourceStats();

				// Call the debug UI manager to update and render its panels
				DebugContext debugContext{
					.DeltaTime = m_FrameStats.DeltaTime,
					.Input = m_DebugInputSystem.CaptureSnapshot(),
					.Main = m_LastMainTimings,
					.Render = renderStats,
					.Resources = resourceStats
				};

				m_DebugUIManager->OnUpdate(debugContext);
				m_DebugUIManager->OnRender(debugContext);

				// Call the GUI system to end the frame
				m_GuiSystem->EndFrame();

				// Submit a frame packet to the render thread
				{
					CDL_PROFILE_SCOPE("Application::Run::FramePacket");
					Timer pumpWaitTimer;
					FramePacket& packet = m_RenderManager->BeginFramePacket();
					mainTimings.PumpWaitMs = static_cast<float>(pumpWaitTimer.ElapsedMilliseconds());
					CDL_PROFILE_SCOPE_METADATA(packet.FrameIndex);

					ExtractToFramePacket(packet);
					m_RenderManager->SubmitFramePacket(packet);

					// Nothing is presented while minimized, so nothing else holds the loop back
					if (m_Window->IsMinimized())
						Platform::SleepCurrentThread(10);
				}
			}

			// Update the frame stats
			Tick endTick = Platform::GetTick();
			m_FrameStats.DeltaTime = TimeStep(static_cast<float>(Platform::ToSeconds(startTick, endTick)));
			m_FrameStats.TotalTime += m_FrameStats.DeltaTime;
			m_FrameStats.FrameCount++;
			startTick = endTick;

			// DeltaTime already spans the whole iteration, end tick to end tick, so it is the main thread's total
			mainTimings.TotalMs = m_FrameStats.DeltaTime.GetMilliseconds();
			m_LastMainTimings = mainTimings;

			CDL_PROFILE_FRAME_NAMED("SimFrame");
		}

		// Wait for the render thread to finish before exiting
		if (m_RenderManager)
			m_RenderManager->JoinRenderThread();

		// Stop the job system before shutting down the application
		m_JobSystem.Stop();

		// Call the application shutdown callback
		OnShutdown();
	}

	void Application::HandlePlatformEvents()
	{
		// If headless, we don't have a window to receive events from, so we skip event handling
		if (m_Specification.Headless)
			return;

		Platform::PumpEvents(m_FrameEvents);
		for (auto& evt : m_FrameEvents)
		{
			std::visit(Overloaded{
				[&](const QuitRequested&) { RequestQuit(); },
				[&](const WindowCloseRequested& e) { if (e.WindowID == m_Window->GetID()) RequestQuit(); },
				[&](const WindowResized& e) {},
				[&](const WindowFocus& e) {},
				[&](const WindowMinimized& e) {},
				[&](const InputEvent& e) 
				{
					// Let the debug UI manager consume the event first so it can toggle visibility of the debug UI before the GUI system or input system consume it
					if (m_DebugUIManager)
						m_DebugUIManager->ConsumeEvent(e);

					// Ahead of the gate, so the console's hotkey can still close it while its input box has the keyboard
					m_DebugInputSystem.ConsumeEvent(e);

					// Releases always pass, or a key held when the GUI took focus would stay down for the game
					const bool guiWantsInput = m_GuiSystem && m_GuiSystem->WantsInput(e);
					const bool isRelease = std::holds_alternative<KeyReleasedEvent>(e) || std::holds_alternative<MouseButtonReleasedEvent>(e);
					if (!isRelease && guiWantsInput)
						return;

					m_InputSystem.ConsumeEvent(e);
				}
				}, evt);
		}
	}

	void Application::ExtractToFramePacket(FramePacket& packet)
	{
		// Clear and push directly into the packet's vectors, since we don't need to keep the data around after submission and we want to avoid a copy
		// plus clear will not free the capacity, so we can reuse it next frame
		packet.TransformData.clear();
		packet.DrawItems.clear();

		//for (size_t i = 0; i < m_ActiveWorld.Entities.size(); ++i)
		//{
		//	Entity& entity = m_ActiveWorld.Entities[i];
		//	auto mesh = m_AssetManager.GetAsset<MeshAsset>(entity.MeshID);
		//	auto texture = m_AssetManager.GetAsset<Texture>(entity.TextureID);

		//	packet.TransformData.push_back(entity.Transform);
		//	packet.DrawItems.push_back({
		//		.Mesh = mesh->GetGPUHandle(),
		//		.Texture = texture ? texture->GetGPUHandle() : GPUTextureHandle{},
		//		.Sampler = SamplerType::LinearClamp,
		//		.TransformIndex = static_cast<uint32_t>(packet.TransformData.size() - 1)
		//	});
		//}

		packet.RenderView = m_ActiveWorld.RenderView;
		packet.Time = m_FrameStats.TotalTime;
		packet.OutputTarget = m_RenderContext.GetOutputTexture();
		packet.Minimized = m_Window->IsMinimized();
		packet.SurfaceSize = m_Window->GetSize();
		m_DebugDrawManager.ExtractDebugDrawData(packet.DebugDraw, m_FrameStats.DeltaTime);
		if (m_GuiSystem)
			m_GuiSystem->ExtractDrawData(packet.GuiDrawData);
	}

}
