#include "PathResolver.h"

#include <array>
#include <cstring>
#include <fstream>

namespace AssetExporter
{
	std::filesystem::path ResolveMotionLink(const std::filesystem::path& inx,
		std::filesystem::path& motionInx)
	{
		std::ifstream file(inx, std::ios::binary | std::ios::ate);
		if (!file || file.tellg() != std::streampos(95268)) return {};

		// 512 motion records, then MotionCount and two keywords.
		file.seekg(396 + 512 * 172 + 12);
		char link[65] = {};
		if (!file.read(link, 64) || !link[0]) return {};
		auto master = ResolveLegacyPath(inx, std::filesystem::path(link).replace_extension(".inx").string());
		if (master.empty()) return {};

		std::ifstream info(master, std::ios::binary);
		info.seekg(64);
		char motion[65] = {};
		if (!info.read(motion, 64) || !motion[0]) return {};
		auto bones = ResolveLegacyPath(master, std::filesystem::path(motion).replace_extension(".smb").string());
		if (!bones.empty()) motionInx = master;
		return bones;
	}

	std::filesystem::path FindClientRoot(const std::filesystem::path& inputPath)
	{
		for (std::filesystem::path current = inputPath.parent_path(); !current.empty(); current = current.parent_path())
		{
			if (_stricmp(current.filename().string().c_str(), "client") == 0)
			{
				return current;
			}
			if (current == current.parent_path())
				break;
		}

		return inputPath.parent_path();
	}

	std::filesystem::path ResolveLegacyPath(const std::filesystem::path& inputPath, const std::string& rawPath)
	{
		if (rawPath.empty())
		{
			return {};
		}

		std::filesystem::path candidate(rawPath);
		if (candidate.is_absolute() && std::filesystem::exists(candidate))
		{
			return candidate;
		}

		const std::filesystem::path assetDirectory = inputPath.parent_path();
		const std::filesystem::path clientRoot = FindClientRoot(inputPath);

		std::array<std::filesystem::path, 4> candidates =
		{
			assetDirectory / candidate,
			clientRoot / candidate,
			assetDirectory / candidate.filename(),
			clientRoot / candidate.filename(),
		};

		for (const std::filesystem::path& option : candidates)
		{
			if (!option.empty() && std::filesystem::exists(option))
			{
				return option;
			}
		}

		return {};
	}
}
