#pragma once

#include "Candle/Platform/Platform.h"
#include "Candle/Utils/SerializerUtils.h"

#include <expected>
#include <format>
#include <filesystem>

#include <ryml.hpp>

namespace Candle {

	//template<typename T>
	//concept IsDerivedSerializer = requires(T t, const std::filesystem::path & path, const typename T::ValueType & value)
	//{
	//	{ T::Write(std::declval<ryml::NodeRef>(), value) } -> std::same_as<void>;
	//	{ T::Read(std::declval<const ryml::NodeRef>(), value) } -> std::same_as<void>;
	//};

	//template<IsDerivedSerializer Derived, typename T>
	template<typename Derived, typename T>
	class Serializer
	{
	public:
		inline static std::expected<void, std::string> Serialize(const std::filesystem::path& path, const T& value)
		{
			ryml::Tree tree;
			ryml::NodeRef root = tree.rootref();
			root |= ryml::MAP;

			// Call the derived class's Write method to serialize the value into the root node
			Derived::Write(root, value);

			// Write the tree to the specified file
			c4::substr out;
			c4::csubstr required = ryml::emit_yaml(tree, out, ryml::EMIT_YAML);
			std::vector<std::byte> buffer(required.len);

			c4::substr view(reinterpret_cast<char*>(buffer.data()), buffer.size());
			ryml::emit_yaml(tree, view);

			auto result = Platform::WriteFile(path, buffer);
			if (!result)
				return std::unexpected(std::format("Failed to write asset file '{}' to disk: {}", path.string(), result.error().OSError));

			return {};
		}

		// Read fills in value, so a caller can hand in parts Read can't create itself, like an AssetFile's properties
		inline static std::expected<T, std::string> Deserialize(const std::filesystem::path& path, T value = {})
		{
			auto fileData = Platform::ReadFile(path);
			if (!fileData)
				return std::unexpected(std::format("Failed to read asset file '{}' from disk: {}", path.string(), fileData.error().OSError));

			ryml::csubstr view(reinterpret_cast<const char*>(fileData->data()), fileData->size());
			ryml::Tree tree = ryml::parse_in_arena(view);
			ryml::NodeRef root = tree.rootref();

			Derived::Read(root, value);
			return value;
		}

	};

}