#include "PathResolver.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace AssetExporter
{
	std::filesystem::path PreferHeadInx(std::filesystem::path path)
	{
		if (_stricmp(path.extension().string().c_str(), ".inf") == 0)
		{
			auto compiled = path;
			compiled.replace_extension(".inx");
			if (std::filesystem::is_regular_file(compiled)) return compiled;
		}
		return path;
	}

	HeadInf ReadHeadInf(const std::filesystem::path& path)
	{
		// Original Korean directives in the client's CP949 encoding.
		constexpr char model[] = "*\xb8\xf0\xbe\xe7\xc6\xc4\xc0\xcf";
		constexpr char link[] = "*\xc6\xc4\xc0\xcf\xbf\xac\xb0\xe1";
		constexpr char high[] = "*\xc1\xa4\xb9\xd0\xb8\xf0\xbe\xe7";
		constexpr char medium[] = "*\xba\xb8\xc5\xeb\xb8\xf0\xbe\xe7";
		constexpr char low[] = "*\xc0\xfa\xc1\xfa\xb8\xf0\xbe\xe7";
		HeadInf result;
		std::ifstream file(path);
		std::vector<std::string> primary, secondary;
		std::string line;
		while (std::getline(file, line))
		{
			std::istringstream row(line);
			std::string key, value;
			if (!(row >> key)) continue;
			if (key == model) row >> std::quoted(result.Model, '"', '\0');
			else if (key == link) row >> std::quoted(result.Link, '"', '\0');
			else if (key == high || key == medium || key == low)
			{
				auto& group = key == high ? primary : secondary;
				while (row >> std::quoted(value))
				{
					if (value.rfind("//", 0) == 0) break;
					group.push_back(value);
				}
			}
		}
		if (!primary.empty())
			for (const auto& name : secondary)
				if (std::none_of(primary.begin(), primary.end(), [&](const auto& other) {
					return _stricmp(name.c_str(), other.c_str()) == 0;
				}))
					result.Secondary.push_back(name);
		return result;
	}

	std::filesystem::path ResolveMotionLink(const std::filesystem::path& inx,
		std::filesystem::path& motionInx)
	{
		std::string link;
		if (_stricmp(inx.extension().string().c_str(), ".inf") == 0)
			link = ReadHeadInf(inx).Link;
		else
		{
			std::ifstream file(inx, std::ios::binary | std::ios::ate);
			if (!file || file.tellg() != std::streampos(95268)) return {};
			// 512 motion records, then MotionCount and two keywords.
			file.seekg(396 + 512 * 172 + 12);
			char raw[65] = {};
			if (!file.read(raw, 64)) return {};
			link = raw;
		}
		if (link.empty()) return {};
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
