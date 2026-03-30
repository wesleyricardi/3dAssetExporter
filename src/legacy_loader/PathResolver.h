#pragma once

#include <filesystem>
#include <string>

namespace AssetExporter
{
	std::filesystem::path FindClientRoot(const std::filesystem::path& inputPath);

	std::filesystem::path ResolveLegacyPath(const std::filesystem::path& inputPath, const std::string& rawPath);
}
