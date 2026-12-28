#include "MaterialLoader.h"

#include <algorithm>
#include <cstring>
#include <set>

namespace AssetExporter
{
	namespace
	{
		std::string ReadCString(const char*& cursor, const char* end)
		{
			const char* start = cursor;
			while (cursor < end && *cursor != '\0')
			{
				++cursor;
			}

			std::string value(start, cursor);
			if (cursor < end)
			{
				++cursor;
			}

			return value;
		}
	}

	bool LoadMaterialGroup(BinaryReader& reader, int materialCount, std::vector<ParsedMaterial>& materials, std::string& error)
	{
		LegacyMaterialGroupHeader header = {};
		if (!reader.Read(header))
		{
			error = "Failed to read material group header.";
			return false;
		}

		materials.clear();
		materials.resize(static_cast<std::size_t>(materialCount));
		const auto pathLess = [](const std::string& a, const std::string& b) {
			return _stricmp(a.c_str(), b.c_str()) < 0;
		};
		std::set<std::string, decltype(pathLess)> maskedTextures(pathLess);

		for (int materialIndex = 0; materialIndex < materialCount; ++materialIndex)
		{
			ParsedMaterial& parsed = materials[static_cast<std::size_t>(materialIndex)];
			if (!reader.Read(parsed.Header))
			{
				error = "Failed to read legacy material entry.";
				return false;
			}

			if (!parsed.Header.InUse)
			{
				continue;
			}
			if (parsed.Header.TextureCounter > 8 || parsed.Header.AnimTexCounter > 32)
			{
				error = "Invalid texture count in legacy material.";
				return false;
			}

			int stringBytes = 0;
			if (!reader.Read(stringBytes) || stringBytes < 0)
			{
				error = "Failed to read legacy material string block length.";
				return false;
			}

			std::vector<char> nameBytes(static_cast<std::size_t>(stringBytes), '\0');
			if (stringBytes > 0 && !reader.ReadBytes(nameBytes.data(), nameBytes.size()))
			{
				error = "Failed to read legacy material string block.";
				return false;
			}

			if (nameBytes.empty())
			{
				continue;
			}
			const char* cursor = nameBytes.data();
			const char* end = cursor + nameBytes.size();

			for (std::uint32_t textureIndex = 0; textureIndex < parsed.Header.TextureCounter; ++textureIndex)
			{
				parsed.TextureNames.push_back(ReadCString(cursor, end));
				std::string opacity = ReadCString(cursor, end);
				// 0x01 marks embedded alpha. The remaining bytes can be a stale path.
				if (!opacity.empty() && opacity.front() == '\x01')
				{
					opacity.clear();
				}
				parsed.TextureAlphaNames.push_back(std::move(opacity));
			}

			// Animated names, if present, are already inside the consumed string block.
			if (parsed.Header.MapOpacity && !parsed.TextureNames.empty())
			{
				maskedTextures.insert(parsed.TextureNames.front());
			}
		}

		// NameA belongs to a shared texture handle. If a material in this group
		// explicitly owns the mask, don't inherit it on the other users.
		for (auto& parsed : materials)
		{
			if (!parsed.Header.MapOpacity && !parsed.TextureNames.empty() &&
				maskedTextures.count(parsed.TextureNames.front()))
				parsed.TextureAlphaNames.front().clear();
		}

		return true;
	}

	bool IsCollisionWallMaterial(const ParsedMaterial& material)
	{
		// Primary: UseState stores the ScriptState flags from the ASE compile.
		if (static_cast<std::uint32_t>(material.Header.UseState) & kLegacyScriptNotView)
		{
			return true;
		}

		// Fallback: texture base name matches "wall.bmp" regardless of path or case.
		// Examples that match: "wall.bmp", "WALL.BMP", "textures/wall.bmp", "stage/debug/wall.bmp"
		if (!material.TextureNames.empty() && !material.TextureNames.front().empty())
		{
			std::string base = std::filesystem::path(material.TextureNames.front()).filename().string();
			std::transform(base.begin(), base.end(), base.begin(),
				[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			if (base == "wall.bmp")
			{
				return true;
			}
		}

		return false;
	}
}
