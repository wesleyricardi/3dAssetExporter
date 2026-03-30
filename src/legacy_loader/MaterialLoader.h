#pragma once

#include "BinaryReader.h"
#include "LegacyFormats.h"

#include <string>
#include <vector>

namespace AssetExporter
{
	struct ParsedMaterial
	{
		LegacyMaterial Header = {};
		std::vector<std::string> TextureNames;
		std::vector<std::string> TextureAlphaNames;
	};

	bool LoadMaterialGroup(BinaryReader& reader, int materialCount, std::vector<ParsedMaterial>& materials, std::string& error);

	// Returns true when a stage material should be treated as collision-only geometry,
	// matching the legacy engine's runtime exclusion from the render pipeline.
	//
	// Primary signal: LegacyMaterial::UseState & kLegacyScriptNotView.
	// This is the "wall:" ScriptState flag from the original ASE source, persisted
	// verbatim into the binary SMD material (smTexture.cpp: UseState = ScriptState).
	//
	// Fallback: texture base filename "wall.bmp" (case-insensitive, path-agnostic),
	// for maps where the binary UseState is zero but the artist followed the naming
	// convention of assigning wall.bmp as the texture file.
	//
	// NOTE: applies only to stage/map geometry. Character and item SMDs do not use
	// the "wall:" script and should never be passed to this function.
	bool IsCollisionWallMaterial(const ParsedMaterial& material);
}
