#pragma once

#include "../LoadedScene.h"

#include <filesystem>
#include <string>

namespace AssetExporter
{
	struct LegacyAssetLoadOptions
	{
		bool FlipWinding = false;
		bool IgnoreTexLink = false;
		bool UseDiagnosticCheckerTexture = false;
		bool UseDiagnosticSolidTexture = false;
		int OnlyMaterialIndex = -1;
		std::filesystem::path BoneFilePath;
		// Optional path to .inx binary file for splitting animation into named clips.
		// If empty, LoadBoneFile auto-detects a .inx in the same directory as the bone file.
		std::filesystem::path MotionInxFilePath;
		// Filter animation clips by MotionFileIdx (0 = base bone file, N = weapon motion file N).
		// -1 (default) = include all clips. When MotionFileFilterMax >= 0, clips are kept
		// if MotionFileIdx is in the inclusive [MotionFileFilter, MotionFileFilterMax] range.
		int MotionFileFilter = -1;
		int MotionFileFilterMax = -1;
		// Optional path to a secondary model (e.g. head/face SMD) to merge into the same scene.
		// For player character INX files this is auto-detected from szSubModelFile at offset 128.
		// Set this to override or supply the sub-model path when loading a bare SMD/INX.
		std::filesystem::path SubModelPath;
		// Optional: if non-null, stage geometry classified as collision-only (materials
		// marked with the legacy "wall:" script / sMATS_SCRIPT_NOTVIEW) is routed here
		// instead of the visual scene. The collision scene contains positions and normals
		// but no textures or UV data, matching the data actually used by the legacy
		// triangle-level collision system (smStage3d.cpp: GetTriangleImact, smGetThroughPlane).
		// Applies only to stage SMD files; character/item SMDs are unaffected.
		LoadedScene* CollisionOutput = nullptr;
	};

	class LegacyAssetLoader
	{
	public:
		bool Load(const std::filesystem::path& inputPath, LoadedScene& scene, std::string& error, const LegacyAssetLoadOptions& options = {}) const;
	};
}
