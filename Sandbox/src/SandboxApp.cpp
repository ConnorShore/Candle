#include "SandboxApp.h"

#include <Candle/Core/Job/JobSystem.h>
#include <Candle/Render/Assets/MeshAsset.h>

#include <imgui.h>

#include <cmath>

namespace Candle {

	SandboxApp::SandboxApp(const ApplicationSpecification& spec)
		: Application(spec)
	{

	}

	void SandboxApp::OnInit(ApplicationContext context)
	{
		// TEMPORARY FOR TESTING
		MeshData testMeshData{
			.Vertices = {
				// +Z
				{ { -0.5f, -0.5f,  0.5f }, 0.0f,{ 0.0f,  0.0f,  1.0f }, 0.0f },
				{ { 0.5f, -0.5f,  0.5f }, 1.0f,{ 0.0f,  0.0f,  1.0f }, 0.0f },
				{ { 0.5f,  0.5f,  0.5f }, 1.0f,{ 0.0f,  0.0f,  1.0f }, 1.0f },
				{ { -0.5f,  0.5f,  0.5f }, 0.0f,{ 0.0f,  0.0f,  1.0f }, 1.0f },
				// -Z
				{ { 0.5f, -0.5f, -0.5f }, 0.0f,{ 0.0f,  0.0f, -1.0f }, 0.0f },
				{ { -0.5f, -0.5f, -0.5f }, 1.0f,{ 0.0f,  0.0f, -1.0f }, 0.0f },
				{ { -0.5f,  0.5f, -0.5f }, 1.0f,{ 0.0f,  0.0f, -1.0f }, 1.0f },
				{ { 0.5f,  0.5f, -0.5f }, 0.0f,{ 0.0f,  0.0f, -1.0f }, 1.0f },
				// +X
				{ { 0.5f, -0.5f,  0.5f }, 0.0f,{ 1.0f,  0.0f,  0.0f }, 0.0f },
				{ { 0.5f, -0.5f, -0.5f }, 1.0f,{ 1.0f,  0.0f,  0.0f }, 0.0f },
				{ { 0.5f,  0.5f, -0.5f }, 1.0f,{ 1.0f,  0.0f,  0.0f }, 1.0f },
				{ { 0.5f,  0.5f,  0.5f }, 0.0f,{ 1.0f,  0.0f,  0.0f }, 1.0f },
				// -X
				{ { -0.5f, -0.5f, -0.5f }, 0.0f,{ -1.0f,  0.0f,  0.0f }, 0.0f },
				{ { -0.5f, -0.5f,  0.5f }, 1.0f,{ -1.0f,  0.0f,  0.0f }, 0.0f },
				{ { -0.5f,  0.5f,  0.5f }, 1.0f,{ -1.0f,  0.0f,  0.0f }, 1.0f },
				{ { -0.5f,  0.5f, -0.5f }, 0.0f,{ -1.0f,  0.0f,  0.0f }, 1.0f },
				// +Y
				{ { -0.5f,  0.5f,  0.5f }, 0.0f,{ 0.0f,  1.0f,  0.0f }, 0.0f },
				{ { 0.5f,  0.5f,  0.5f }, 1.0f,{ 0.0f,  1.0f,  0.0f }, 0.0f },
				{ { 0.5f,  0.5f, -0.5f }, 1.0f,{ 0.0f,  1.0f,  0.0f }, 1.0f },
				{ { -0.5f,  0.5f, -0.5f }, 0.0f,{ 0.0f,  1.0f,  0.0f }, 1.0f },
				// -Y
				{ { -0.5f, -0.5f, -0.5f }, 0.0f,{ 0.0f, -1.0f,  0.0f }, 0.0f },
				{ { 0.5f, -0.5f, -0.5f }, 1.0f,{ 0.0f, -1.0f,  0.0f }, 0.0f },
				{ { 0.5f, -0.5f,  0.5f }, 1.0f,{ 0.0f, -1.0f,  0.0f }, 1.0f },
				{ { -0.5f, -0.5f,  0.5f }, 0.0f,{ 0.0f, -1.0f,  0.0f }, 1.0f }
			},
			.Indices = {
				 0,  1,  2,   2,  3,  0,
				 4,  5,  6,   6,  7,  4,
				 8,  9, 10,  10, 11,  8,
				12, 13, 14,  14, 15, 12,
				16, 17, 18,  18, 19, 16,
				20, 21, 22,  22, 23, 20
			}
		};

		auto assetIds = context.AssetManager.FindOrImport(GetSpecification().EngineAssetDir / "textures/box.jpg", GetSpecification().EngineAssetDir / "assetCache");
		if (!assetIds)
		{
			CDL_ERROR(LogChannel::Asset, "Failed to import asset: {}", assetIds.error().Message);
			return;
		}
		m_BoxTexHandle = AssetHandle<Texture>{ assetIds->front() };

		auto bigAssetIds = context.AssetManager.FindOrImport(GetSpecification().EngineAssetDir / "textures/sample-10mb.png", GetSpecification().EngineAssetDir / "assetCache");
		if (!bigAssetIds)
		{
			CDL_ERROR(LogChannel::Asset, "Failed to import asset: {}", bigAssetIds.error().Message);
			return;
		}
		m_BigTexHandle = AssetHandle<Texture>{ bigAssetIds->front() };

		auto massiveAssetIds = context.AssetManager.FindOrImport(GetSpecification().EngineAssetDir / "textures/MassiveTest.png", GetSpecification().EngineAssetDir / "assetCache");
		if (!massiveAssetIds)
		{
			CDL_ERROR(LogChannel::Asset, "Failed to import asset: {}", massiveAssetIds.error().Message);
			return;
		}
		m_MassiveTexHandle = AssetHandle<Texture>{ massiveAssetIds->front() };

		context.AssetManager.LoadAsync<Texture>(m_BoxTexHandle);
		context.AssetManager.LoadAsync<Texture>(m_BigTexHandle);
		
		//auto texture = context.AssetManager.Load<Texture>(m_TextureHandle);
		//if (!texture)
		//{
		//	CDL_ERROR(LogChannel::Asset, "Failed to load texture: {}", texture.error().Message);
		//	return;
		//}

		//SharedPtr<MeshAsset> meshAsset = SharedPtr<MeshAsset>::Create("TestMesh", std::move(testMeshData));
		//uint64_t meshId = context.AssetManager.LoadAsset(meshAsset);

		//TextureData data{
		//	.Sampler{ SamplerType::LinearWrap }
		//};
		//SharedPtr<Texture> textureAsset = SharedPtr<Texture>::Create("TestTexture", GetSpecification().EngineAssetDir / "textures/box.jpg", std::move(data));
		//uint64_t textureId = context.AssetManager.LoadAsset(textureAsset);

		const glm::vec3 texturedCubePosition{ 0.0f, 0.0f, 0.0f };
		const glm::vec3 magentaCubePosition{ -0.8f, -1.4f, -2.1f };

		// Textured cube
		std::vector<Entity> entities;
		//entities.push_back({
		//	.MeshID = meshId,
		//	.TextureID = textureId,
		//	.Transform = glm::translate(glm::mat4(1.0f), texturedCubePosition)
		//	});
		//// Magenta cube
		//entities.push_back({
		//	.MeshID = meshId,
		//	.TextureID = 0,	// No texture, fallback to error texture
		//	.Transform = glm::scale(glm::translate(glm::mat4(1.0f), magentaCubePosition), glm::vec3(1.5f))
		//	});

		// Set up the world with the entities
		context.ActiveWorld.Entities = entities;

		m_CameraPose.Orientation = glm::quatLookAt(glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(0.0f, 1.0f, 0.0f));

		CDL_INFO(LogChannel::Application, "SandboxApp initialized!");
	}

	void SandboxApp::OnUpdate(UpdateContext context)
	{
		constexpr uint64_t kMassiveLoadFrame = 300;
		static uint64_t frameNumber = 0;
		++frameNumber;

		// Swap which one is commented between captures; Load doesn't know about a LoadAsync already in flight
		if (frameNumber == kMassiveLoadFrame)
		{
			CDL_PROFILE_SCOPE("Sandbox Load Massive Texture");
			context.AppContext.AssetManager.LoadAsync<Texture>(m_MassiveTexHandle);

			//auto massiveTexture = context.AppContext.AssetManager.Load<Texture>(m_MassiveTexHandle);
			//if (!massiveTexture)
			//	CDL_ERROR(LogChannel::Asset, "Failed to load massive texture: {}", massiveTexture.error().Message);
		}

		static bool loadedBox = false;
		if (!loadedBox)
		{
			auto textureStatus = context.AppContext.AssetManager.GetStatus(m_BoxTexHandle);
			switch (textureStatus)
			{
			case AssetStatus::Loaded:
				CDL_INFO(LogChannel::Asset, "Box texture asset {} is loaded", m_BoxTexHandle.ID);
				loadedBox = true;
				break;
			case AssetStatus::Loading:
				CDL_INFO(LogChannel::Asset, "Box texture asset {} is loading", m_BoxTexHandle.ID);
				break;
			case AssetStatus::Unloaded:
				CDL_INFO(LogChannel::Asset, "Box texture asset {} is unloaded", m_BoxTexHandle.ID);
				break;
			case AssetStatus::Invalid:
				CDL_ERROR(LogChannel::Asset, "Box texture asset {} is invalid", m_BoxTexHandle.ID);
				break;
			}
		}

		static bool loadedBig = false;
		if (!loadedBig)
		{
			auto textureStatus = context.AppContext.AssetManager.GetStatus(m_BigTexHandle);
			switch (textureStatus)
			{
			case AssetStatus::Loaded:
				CDL_INFO(LogChannel::Asset, "Big texture asset {} is loaded", m_BigTexHandle.ID);
				loadedBig = true;
				break;
			case AssetStatus::Loading:
				CDL_INFO(LogChannel::Asset, "Big texture asset {} is loading", m_BigTexHandle.ID);
				break;
			case AssetStatus::Unloaded:
				CDL_INFO(LogChannel::Asset, "Big texture asset {} is unloaded", m_BigTexHandle.ID);
				break;
			case AssetStatus::Invalid:
				CDL_ERROR(LogChannel::Asset, "Big texture asset {} is invalid", m_BigTexHandle.ID);
				break;
			}
		}

		static bool loadedMassive = false;
		if (frameNumber >= kMassiveLoadFrame && !loadedMassive)
		{
			auto textureStatus = context.AppContext.AssetManager.GetStatus(m_MassiveTexHandle);
			switch (textureStatus)
			{
			case AssetStatus::Loaded:
				CDL_INFO(LogChannel::Asset, "Massive texture asset {} is loaded", m_MassiveTexHandle.ID);
				loadedMassive = true;
				break;
			case AssetStatus::Loading:
				CDL_INFO(LogChannel::Asset, "Massive texture asset {} is loading", m_MassiveTexHandle.ID);
				break;
			case AssetStatus::Unloaded:
				CDL_INFO(LogChannel::Asset, "Massive texture asset {} is unloaded", m_MassiveTexHandle.ID);
				break;
			case AssetStatus::Invalid:
				CDL_ERROR(LogChannel::Asset, "Massive texture asset {} is invalid", m_MassiveTexHandle.ID);
				break;
			}
		}

		//RequestQuit();	// TEMPORARY, just to test the app lifecycle

		// Update textured cube transform to spin it
		//Entity& cubeEntity = context.AppContext.ActiveWorld.Entities[0];
		//cubeEntity.Transform = glm::rotate(cubeEntity.Transform, glm::radians(45.0f) * context.DeltaTime.GetSeconds(), glm::normalize(glm::vec3(1.0f, 1.0f, 0.0f)));

		// Match the camera to the window's shape, or the image stretches
		// TODO: Fix output size in future, this currently doesn't sync with swapchain extent, so the aspect ratio is wrong for the camera if the window is resized
		//const glm::uvec2 outputSize = context.Render.GetOutputSize();
		//m_CameraPose = UpdateSimpleController(m_CameraController, m_CameraPose, context.Input, context.DeltaTime);
		//context.AppContext.ActiveWorld.RenderView = MakeRenderView(m_CameraPose, m_CameraLens, static_cast<float>(outputSize.x) / outputSize.y);

		//static bool drawn = false;
		//if (!drawn)
		//{
		//	DebugDraw::Cube(glm::vec3(2.0f, 2.0f, 0.0f), glm::vec3(1.0f), glm::vec4(1.0f, 0.0f, 1.0f, 1.0f), { .Duration{ 3.0f }, .LineWidth{ 3.0f }, .DepthTest{ true } });
		//	DebugDraw::Cube(glm::vec3(-2.0f, 2.0f, 0.0f), glm::vec3(1.0f), glm::vec4(1.0f, 0.0f, 1.0f, 1.0f), { .Duration{ 1.5f }, .DepthTest{ true } });

		//	DebugDraw::Point(glm::vec3(-1.0f, 0.0f, 0.0f), glm::vec4(0.0f, 1.0f, 0.0f, 1.0f), { .Duration{ 5.0f }, .DepthTest{ false } });
		//	DebugDraw::Point(glm::vec3(1.0f, 0.0f, 0.0f), glm::vec4(0.0f, 1.0f, 0.0f, 1.0f), { .Duration{ 5.0f }, .DepthTest{ false } });
		//	DebugDraw::Line(glm::vec3(-1.0f, 0.0f, 0.0f), glm::vec3(1.0f, 0.0f, 0.0f), glm::vec4(1.0f, 1.0f, 0.0f, 1.0f), { .Duration{ 5.0f }, .DepthTest{ false } });

		//	DebugDraw::Circle(glm::vec3(0.0f, -2.0f, 1.0f), glm::vec3(1.0f, 0.0f, 0.0f), 1.5f, glm::vec4(0.0f, 1.0f, 0.0f, 1.0f), { .Duration{ DebugDraw::kUnlimitedDuration }, .DepthTest{ true } });

		//	DebugDraw::Sphere(glm::vec3(0.0f), 10.0f, glm::vec4(0.2f, 0.8f, 0.4f, 1.0f), { .Duration{ 3.5f }, .LineWidth{ 10.0f }, .DepthTest{ true } });

		//	drawn = true;
		//}

		//// Show the world in a window when it renders to a texture
		//if (!context.Render.IsRenderingToSwapChain())
		//{
		//	ImGui::DockSpaceOverViewport();

		//	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
		//	ImGui::Begin("Scene");
		//	const ImVec2 size = ImGui::GetContentRegionAvail();
		//	context.Render.SetOutputSize({ size.x, size.y });
		//	ImGui::Image(context.Render.GetOutputTextureID(), size);
		//	ImGui::End();
		//	ImGui::PopStyleVar();
		//}

		//ImGui::ShowDemoWindow();
	}

	void SandboxApp::OnShutdown()
	{
		CDL_INFO(LogChannel::Application, "SandboxApp shutdown!");
	}

}