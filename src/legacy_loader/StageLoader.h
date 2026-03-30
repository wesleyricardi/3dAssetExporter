#pragma once

#include "LegacyFormats.h"
#include "BinaryReader.h"
#include "../LoadedScene.h"
#include "LegacyAssetLoader.h"

#include <filesystem>
#include <string>

namespace AssetExporter
{
	bool LoadStage(
		const std::filesystem::path& inputPath,
		const std::filesystem::path& modelPath,
		const LegacyDataFileHeader& fileHeader,
		BinaryReader& reader,
		LoadedScene& scene,
		std::string& error,
		const LegacyAssetLoadOptions& options);
}
