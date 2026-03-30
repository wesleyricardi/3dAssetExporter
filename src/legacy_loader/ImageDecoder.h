#pragma once

#include <filesystem>
#include <vector>

namespace AssetExporter
{
	bool UnlockLegacyImage(std::vector<unsigned char>& bytes, const std::filesystem::path& path);

	bool DecodeLegacyImage(
		const std::filesystem::path& imagePath,
		std::vector<unsigned char>& pixels,
		int& width,
		int& height,
		int& components);
}
