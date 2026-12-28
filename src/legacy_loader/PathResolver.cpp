#include "PathResolver.h"

#include <array>
#include <cstring>

namespace AssetExporter
{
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
