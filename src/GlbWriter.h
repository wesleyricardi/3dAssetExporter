#pragma once

#include "ExportScene.h"

#include <filesystem>
#include <string>

namespace AssetExporter
{
	class GlbWriter
	{
	public:
		bool Write(const ExportScene& scene, const std::filesystem::path& outputPath, std::string& error) const;
	};
}
