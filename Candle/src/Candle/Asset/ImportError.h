#pragma once

#include <string>
#include <cstdint>

namespace Candle {

	enum class ImportErrorCode : uint8_t
	{
		InvalidSourcePath,
		InvalidDestinationPath,
		NoImporterFound,
		NoLoaderFound,
		AssetCreationFailed,
		AssetAlreadyExists,
		ImportFailed	// TODO: Split this up to different failure cases
	};

	struct ImportError
	{
		ImportErrorCode Code{ ImportErrorCode::ImportFailed };
		std::string Message;
	};

}