#pragma once

#include "MaterialLoader.h"
#include "LegacyAssetLoader.h"

#include <filesystem>

namespace AssetExporter
{
	LoadedMaterial LoadSurfaceMaterial(
		const std::filesystem::path& inputPath, const ParsedMaterial& source,
		std::size_t index, LoadedScene& scene, const LegacyAssetLoadOptions& options, bool stage = false);

	const LegacyTexLink* ResolveTexLink(const std::vector<LegacyTexLink>& links,
		std::uint32_t base, std::uint32_t address);

	int EnsureDiagnosticCheckerTexture(LoadedScene& scene);

	int EnsureDiagnosticSolidTexture(LoadedScene& scene);
}
