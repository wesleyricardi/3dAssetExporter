#pragma once

#include "ExportScene.h"

#include <filesystem>
#include <string>

namespace AssetExporter
{
	struct ExportScene;

	class LegacySmdParser
	{
	public:
		bool ParseModel(const std::filesystem::path& inputPath, ExportScene& scene, std::string& error) const;
	};
}
