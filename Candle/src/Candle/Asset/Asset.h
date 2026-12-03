#pragma once

#include "Candle/Core/Logger.h"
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

	constexpr std::string_view AssetTypeToTag(AssetType type)
	{
		switch (type)
		{
		case AssetType::Texture: return "tex";
		case AssetType::Material: return "mat";
		case AssetType::Mesh: return "mesh";
		case AssetType::Model: return "model";
		case AssetType::Shader: return "shader";
		default:
			CDL_CORE_ASSERT(false, "Unknown asset type");
			return "unknown";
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