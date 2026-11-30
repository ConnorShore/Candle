#pragma once

#include "Candle/Core/Memory/SharedPtr.h"

#include <string>
#include <filesystem>

namespace Candle {

	enum class AssetType
	{
		Texture,
		Material,
		Mesh,
		Model,
		Shader
	};

	constexpr std::string_view AssetTypeToExt(AssetType type)
	{
		switch (type)
		{
		case AssetType::Texture: return ".ctex";
		case AssetType::Material: return ".cmat";
		case AssetType::Mesh: return ".cmesh";
		case AssetType::Model: return ".cmodel";
		case AssetType::Shader: return ".cshader";
		default:
			CDL_CORE_ASSERT(false, "Unknown asset type");
			return ".casset";
		}
	}

	// Placeholder for now
	class Asset
	{
	public:
		virtual ~Asset() = default;
		virtual AssetType GetType() const = 0;
	};

	template<typename T>
	concept IsAsset = std::derived_from<T, Asset>
		&& requires { { T::kType } -> std::convertible_to<AssetType>; };
}