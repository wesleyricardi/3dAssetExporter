#pragma once

#include "LegacyFormats.h"
#include "../LoadedScene.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>

namespace AssetExporter
{
	// Per-bone data extracted from SMB file.
	struct BoneData
	{
		int NodeIndex = -1;
		std::int64_t s1, s2, s3, s4, s5, s6, s7, s8, s9, s10, s11, s12;
		std::int64_t denom;
		float wx = 0.0f, wy = 0.0f, wz = 0.0f;
		float qx = 0.0f, qy = 0.0f, qz = 0.0f, qw = 1.0f;
		float sx = 1.0f, sy = 1.0f, sz = 1.0f;
		float tmwx = 0.0f, tmwy = 0.0f, tmwz = 0.0f;  // World pos from Tm[3] (game Z-up)
		// True when the quaternion at offset 628 (bq*) is world-space rotation.
		// Detected by checking if the position at offset 656 (bpx/y/z) matches Tm world pos.
		// Biped bones (acero, buma) store world rotation at 628; non-biped store local rotation.
		bool usesWorldRot = false;
	};

	// Build a column-major 4x4 inverse bind matrix from world quaternion + translation.
	void ComputeInverseBindMatrix(float qx, float qy, float qz, float qw, float tx, float ty, float tz, float* mat16);

	bool LoadBoneFile(
		const std::filesystem::path& bonePath,
		LoadedScene& scene,
		std::map<std::string, BoneData>& boneMap,
		std::string& error,
		const std::filesystem::path& inxPath = {},
		int motionFileFilter = -1,
		int motionFileFilterMax = -1, bool stageObject = false);
}
