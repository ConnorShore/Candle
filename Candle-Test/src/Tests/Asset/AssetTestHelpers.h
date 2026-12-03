#pragma once

// Stand-in asset types, a recording handler, and an importer and loader for them, so the asset system is tested without
// any renderer.

#include <Candle/Asset/Asset.h>
#include <Candle/Asset/AssetHandler.h>
#include <Candle/Asset/IAssetImporter.h>
#include <Candle/Asset/IAssetLoader.h>

#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Candle::Test {

	// Two asset types, so a test can ask for one as the other.
	struct TextureStub : Asset
	{
		inline static constexpr AssetType kType = AssetType::Texture;
		AssetType GetType() const override { return kType; }

		std::string Name;
		std::string Contents;
	};

	struct MaterialStub : Asset
	{
		inline static constexpr AssetType kType = AssetType::Material;
		AssetType GetType() const override { return kType; }
	};

	// Appends every asset it is handed; the vectors belong to the test, since the manager takes the handler.
	class TextureStubHandler : public AssetHandler<TextureStub>
	{
	public:
		TextureStubHandler(std::vector<TextureStub*>& loaded, std::vector<TextureStub*>& unloaded)
			: m_Loaded(loaded), m_Unloaded(unloaded) {}

	protected:
		void Load(TextureStub& asset) override { m_Loaded.push_back(&asset); }
		void Unload(TextureStub& asset) override { m_Unloaded.push_back(&asset); }

	private:
		std::vector<TextureStub*>& m_Loaded;
		std::vector<TextureStub*>& m_Unloaded;
	};

	struct StubProperties : AssetProperties
	{
		void Read(ryml::ConstNodeRef) override {}
		void Write(ryml::NodeRef) const override {}
	};

	// A ".stub" file holds one TextureStub, cooked as the file's bytes unchanged.
	class StubImporter : public IAssetImporter
	{
	public:
		std::span<const std::string_view> GetSupportedExtensions() const override
		{
			static constexpr std::string_view kExtensions[] = { ".stub" };
			return kExtensions;
		}

		uint32_t GetVersion() const override { return 1u; }

		std::expected<std::vector<ImportedAssetDesc>, ImportError> Discover(const SourceFile&) override
		{
			std::vector<ImportedAssetDesc> descs;
			descs.push_back({ .Type = TextureStub::kType, .SubPath = "", .DefaultProperties = ScopedPtr<StubProperties>::Create() });
			return descs;
		}

		std::expected<std::vector<std::byte>, ImportError> Cook(const SourceFile& source, std::string_view, const AssetProperties&) override
		{
			return std::vector<std::byte>(source.Bytes.begin(), source.Bytes.end());
		}
	};

	// A stub file holding exactly this fails that step of the load.
	inline constexpr std::string_view kFailLoad = "fail load";
	inline constexpr std::string_view kFailCreate = "fail create";

	struct StubLoadedAsset : LoadedAsset
	{
		std::string Contents;
	};

	// The names the loader created and unloaded; the test owns it, since the manager takes the loader.
	struct LoaderRecord
	{
		std::vector<std::string> Created;
		std::vector<std::string> Unloaded;
	};

	class TextureStubLoader : public IAssetLoader
	{
	public:
		explicit TextureStubLoader(LoaderRecord& record) : m_Record(record) {}

		AssetType GetAssetType() const override { return TextureStub::kType; }
		ScopedPtr<AssetProperties> CreateProperties() const override { return ScopedPtr<StubProperties>::Create(); }

		std::expected<ScopedPtr<LoadedAsset>, AssetLoadError> Load(AssetID id, std::span<const std::byte> cookedBytes) override
		{
			std::string contents(reinterpret_cast<const char*>(cookedBytes.data()), cookedBytes.size());
			if (contents == kFailLoad)
				return std::unexpected(AssetLoadError{ AssetLoadErrorCode::InvalidCookedData, "Stub load failed" });

			ScopedPtr<StubLoadedAsset> loaded = ScopedPtr<StubLoadedAsset>::Create();
			loaded->ID = id;
			loaded->Type = TextureStub::kType;
			loaded->Contents = std::move(contents);
			return loaded;
		}

		std::expected<ScopedPtr<Asset>, AssetLoadError> Create(LoadedAsset* loaded, AssetProperties*, std::string_view debugName) override
		{
			const auto* stub = static_cast<StubLoadedAsset*>(loaded);
			if (stub->Contents == kFailCreate)
				return std::unexpected(AssetLoadError{ AssetLoadErrorCode::InvalidProperties, "Stub create failed" });

			ScopedPtr<TextureStub> texture = ScopedPtr<TextureStub>::Create();
			texture->Name = std::string(debugName);
			texture->Contents = stub->Contents;
			m_Record.Created.push_back(texture->Name);
			return texture;
		}

		void Unload(Asset& asset) override { m_Record.Unloaded.push_back(static_cast<TextureStub&>(asset).Name); }

	private:
		LoaderRecord& m_Record;
	};

}
