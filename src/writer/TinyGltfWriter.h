#pragma once

#include "../LoadedScene.h"

#include <filesystem>
#include <string>

namespace AssetExporter
{
	LoadedScene CreateBootstrapScene();

	class TinyGltfWriter
	{
	public:
		bool Write(
			const LoadedScene& scene,
			const std::filesystem::path& outputPath,
			std::string& error,
			bool embedTextures = true,
			bool diagnosticDoubleSided = false,
			bool omitNormals = false,
			bool forceOpaque = false) const;
	};
}
