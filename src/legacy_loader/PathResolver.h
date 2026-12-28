#pragma once

#include <filesystem>
#include <string>

namespace AssetExporter
{
	// Resolve smMODELINFO::szLinkFile and its master INX's szMotionFile.
	std::filesystem::path ResolveMotionLink(const std::filesystem::path& inx,
		std::filesystem::path& motionInx);

	std::filesystem::path FindClientRoot(const std::filesystem::path& inputPath);

	std::filesystem::path ResolveLegacyPath(const std::filesystem::path& inputPath, const std::string& rawPath);
}
