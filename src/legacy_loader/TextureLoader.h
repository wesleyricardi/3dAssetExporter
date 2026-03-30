#pragma once

#include "MaterialLoader.h"
#include "../LoadedScene.h"

#include <filesystem>

namespace AssetExporter
{
	bool LoadTexture(const std::filesystem::path& inputPath, const ParsedMaterial& material, LoadedScene& scene);

	int FindTextureIndex(const LoadedScene& scene, const std::filesystem::path& resolvedPath);

	int EnsureDiagnosticCheckerTexture(LoadedScene& scene);

	int EnsureDiagnosticSolidTexture(LoadedScene& scene);
}
