#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace AssetExporter
{
	struct AnimClip
	{
		std::string Name;
		float StartSec      = 0.0f;
		float EndSec        = 0.0f;
		bool  Loop          = false;
		std::array<std::uint32_t, 4> EventTicks{};
		int   MotionFileIdx = 0;  // 0 = base bone file, >0 = weapon motion file index
		std::uint32_t State = 0;
		int EntryIndex      = -1;
		std::vector<int> ItemIndices;
	};

	// Returns the human-readable animation state name for the given CHRMOTION_STATE value,
	// or nullptr if the state is not a recognized base state.
	// Handles stand/walk/run/attack/skill/talk_* etc.
	// Does NOT handle weapon stance states (sinWA1|sinXX) — use WeaponStateToClipName for those.
	const char* StateToName(std::uint32_t state);

	// Returns the weapon type name component from a sinWXX weapon animation state value.
	// e.g. sinWA1|sin01 (0x01010100) -> "axe", sinWS1|sin13 (0x01060D00) -> "sword".
	// Returns nullptr if the state is not in the sinWXX group (high byte != 0x01).
	const char* WeaponTypeFromState(std::uint32_t state);

	// Generates a clip name for a sinWXX weapon animation state.
	// e.g. sinWA1|sin01 (0x01010100) -> "axe_01", sinWS1|sin13 (0x01060D00) -> "sword_13".
	// Returns an empty string if the state is not a recognized weapon state.
	std::string WeaponStateToClipName(std::uint32_t state);

	// Scans a binary .inx file and returns the weapon type name if it contains
	// sinWXX-class clips (player weapon motion sets).
	// Returns nullptr if no weapon-class state is found, the file is missing, or wrong size.
	const char* DetectWeaponTypeFromInx(const std::filesystem::path& inxPath);

	// Reads animation clip ranges from a binary .inx file (raw dump of smMODELINFO, 95268 bytes).
	// Handles both base CHRMOTION_STATE values and sinWXX weapon stance states.
	// Returns an empty vector if the file is missing, wrong size, or has no valid clips.
	std::vector<AnimClip> ReadAnimClipsFromInx(const std::filesystem::path& inxPath);

	// Auto-detect a .inx file alongside a bone file.
	// Prefers exact stem match; falls back to any .inx in the directory.
	std::filesystem::path FindInxNear(const std::filesystem::path& bonePath);
}
