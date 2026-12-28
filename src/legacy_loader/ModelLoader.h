#pragma once

#include "BoneLoader.h"
#include "LegacyFormats.h"
#include "BinaryReader.h"
#include "../LoadedScene.h"
#include "LegacyAssetLoader.h"

#include <filesystem>
#include <map>
#include <string>

namespace AssetExporter
{
	bool LoadModel(
		const std::filesystem::path& inputPath,
		const LegacyDataFileHeader& fileHeader,
		BinaryReader& reader,
		LoadedScene& scene,
		std::string& error,
		const LegacyAssetLoadOptions& options,
		const std::map<std::string, BoneData>& boneMap,
		const std::vector<std::string>& secondaryObjects = {});
}
