#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace AssetExporter
{
	std::filesystem::path PreferHeadInx(std::filesystem::path path);

	struct HeadInf
	{
		std::string Model;
		std::string Link;
		std::vector<std::string> Secondary;
	};
	HeadInf ReadHeadInf(const std::filesystem::path& path);

	// Resolve smMODELINFO::szLinkFile and its master INX's szMotionFile.
	std::filesystem::path ResolveMotionLink(const std::filesystem::path& inx,
		std::filesystem::path& motionInx);

	std::filesystem::path FindClientRoot(const std::filesystem::path& inputPath);

	std::filesystem::path ResolveLegacyPath(const std::filesystem::path& inputPath, const std::string& rawPath);
}
