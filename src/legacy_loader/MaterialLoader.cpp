#include "MaterialLoader.h"

#include <algorithm>
#include <cstring>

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

			const char* cursor = nameBytes.data();
			const char* end = cursor + nameBytes.size();

			for (std::uint32_t textureIndex = 0; textureIndex < parsed.Header.TextureCounter; ++textureIndex)
			{
				parsed.TextureNames.push_back(ReadCString(cursor, end));
				parsed.TextureAlphaNames.push_back(ReadCString(cursor, end));
			}

			// The legacy save format appends animated texture names after the
			// base texture names. We do not export them yet, but we must still
			// consume them to keep the binary stream aligned with the vertex
			// block that follows the material group.
			for (std::uint32_t textureIndex = 0; textureIndex < parsed.Header.AnimTexCounter; ++textureIndex)
			{
				(void)ReadCString(cursor, end);
				(void)ReadCString(cursor, end);
			}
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
