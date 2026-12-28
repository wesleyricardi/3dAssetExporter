#include "AnimationLoader.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <sstream>
#include <unordered_map>

namespace AssetExporter
{
	namespace
	{
		const char* SkillIndexToName(unsigned index)
		{
			static const char* const kSkillNames[] = {
				"xxxxxxxxxxxxx", "ExtremeShield", "MechanicBomb", "PhysicalAbsorption", "PoisonAttribute",
				"roundimpact", "Maximize", "Automation", "Spark", "MetalArmor", "GrandSmash", "MechanicMastery",
				"SparkShield", "IMPULSION", "COMPULSION", "MAGNETICSPHERE", "METALGOLEM", "LandMining",
				"HyperSonic", "RollingSmash", "PowerEnhance", "MeleeMastery", "FireAttribute", "Raving", "Impact",
				"TripleImpact", "BrutalSwing", "Roar", "RageofZecram", "Concentration", "AvangingCrash",
				"SwiftAxe", "BoneSmash", "DESTROYER", "BERSERKER", "CYCLONESTRIKE", "BoostHealth", "DOWNHIT",
				"POWERDASH", "MOTALBLOW", "BLOODYBERSERKER", "PikeWind", "IceAttribute", "CriticalHit",
				"JumpingCrash", "GroundPike", "Tornado", "WeaponDefenceMastery", "Expansion", "VenomSpear",
				"Vanish", "CriticalMastery", "ChainLance", "ASSASSINEYE", "CHARGINGSTRIKE", "VAGUE",
				"SHADOWMASTER", "DANCINGREAPER", "FINALSPEAR", "AMPLIFIED", "SIDESPINATTACK", "ScoutHawk",
				"ShootingMastery", "WindArrow", "PerfectAim", "DionsEye", "Falcon", "ArrowofRage", "Avalanche",
				"ElementalShot", "GoldenFalcon", "BombShot", "Perforation", "RECALLWOLVERIN", "EvasionMastery",
				"PHOENIXSHOT", "FORCEOFNATURE", "EVADESHOT", "THUNDERROOP", "NATURESPLASH", "CIRCLETRAP",
				"SwordBlast", "HolyBody", "PhysicalTraning", "DoubleCrash", "holyteam", "Brandish", "Piercing",
				"DrasticSpirit", "SwordMastery", "Divineinhalation", "HolyIncantation", "GrandCross",
				"DIVINEPIERCING", "DIVINEPIERCING2", "DIVINEPIERCING3", "GODLYSHIELD", "GODSBLESS",
				"SWORDOFJUSTICE", "SOULBREAKER", "CRESCENTMOON", "SAINTBLADE", "HOLYBENEDIC", "ShieldStrike",
				"Farina", "ThrowingMastery", "VigorSpear", "Windy", "TwistJavelin", "SoulSucker", "FireJavelin",
				"SplitJavelin", "TriumphOfValhalla", "LightningJavelin", "StormJavelin", "HALLOFVALHALLA",
				"XRAGE", "FROSTJAVELIN", "VENGEANCE", "TALARIA", "GALAXYCOUP", "SUMMONARCUDA", "SNIPPYFEAR",
				"Healing", "HolyBolt", "MultiSpark", "HolyMind", "Meditation", "DivineLightning",
				"HolyReflection", "GrandHealing", "VigorBall", "Resurrection", "Extinction", "VirtualLife",
				"GLACIALSPIKE", "REGENERATIONFIELD", "CHAINLIGHTNING", "SUMMONMUSPELL", "SpiritImpact",
				"PiercingIce", "SummonRamiel", "BlessingKrishna", "Agony", "FireBolt", "Zenith", "FireBall",
				"MentalMastery", "ColumnOfWater", "EnchantWeapon", "DeadRay", "EnergyShield", "Diastrophism",
				"SpiritElemental", "DancingSword", "FIREELEMENTAL", "FLAMEWAVE", "DISTORTION", "METEO",
				"Silraphim", "Vistenus", "Primaignis", "Thirdanima", "Stingger", "RunningHit",
				"DualSwordMastery", "Wisp", "VenomThrone", "Alas", "SoulShock", "AttackMastery", "SoreSword",
				"BeatUp", "Inpes", "Blind", "FrostWind", "CriticalMastery", "Polluted", "PastingShadow",
				"ShadowBomb", "RisingSlash", "ViolenceStab", "Storm", "DarkBolt", "DarkWave", "CurseLazy",
				"InnerPeace", "SpiritualFlare", "SoulManacle", "ChasingHunt", "AdventMigal", "RainMaker",
				"LandOfGhost", "Haunt", "Scratch", "RecallBloodyKnight", "Judgement", "AdventMidranda",
				"MourningOfPray", "Creed", "PressOfDeity", "GhostyNail", "HighRegeneration", "Lowkick",
				"StrengthMastery", "DoubleBackspinBlow", "HyperStraight", "RageUp", "Patriot", "RushElbow",
				"StaminaMastery", "InstantBulkUp", "TigerCannon", "WarCry", "JumpingHeelKick", "Combination",
				"Steelers", "BodyCheck", "Typhoon", "DefenceMastery", "HuntingHawk", "LineBreaking",
				"HardTraining", "JUMPATTACK", "CONTATTACK1", "CONTATTACK2", "CONTATTACK3", "CONTATTACK4",
			};

			return index < (sizeof(kSkillNames) / sizeof(kSkillNames[0])) ? kSkillNames[index] : nullptr;
		}

		std::string SanitizeToken(const std::string& value)
		{
			std::string out;
			out.reserve(value.size() + 8);

			for (std::size_t i = 0; i < value.size(); ++i)
			{
				const unsigned char c = static_cast<unsigned char>(value[i]);
				const unsigned char prev = i > 0 ? static_cast<unsigned char>(value[i - 1]) : 0;
				const unsigned char next = (i + 1) < value.size() ? static_cast<unsigned char>(value[i + 1]) : 0;

				if (std::isalnum(c))
				{
					const bool splitCamel =
						i > 0 &&
						std::isupper(c) &&
						(std::islower(prev) || (std::isupper(prev) && std::islower(next)));
					if (splitCamel && !out.empty() && out.back() != '_')
						out.push_back('_');
					out.push_back(static_cast<char>(std::tolower(c)));
				}
				else if (!out.empty() && out.back() != '_')
				{
					out.push_back('_');
				}
			}

			while (!out.empty() && out.back() == '_')
				out.pop_back();

			return out;
		}

		const char* JobBitToName(std::uint32_t bit)
		{
			switch (bit)
			{
				case 0x0001: return "fighter";
				case 0x0002: return "mechanician";
				case 0x0004: return "archer";
				case 0x0008: return "pikeman";
				case 0x0010: return "atalanta";
				case 0x0020: return "knight";
				case 0x0040: return "magician";
				case 0x0080: return "priest";
				case 0x0100: return "assassin";
				case 0x0200: return "shaman";
				case 0x0400: return "martial";
				default:     return nullptr;
			}
		}

		std::string HexIndex(unsigned value)
		{
			char buf[8];
			std::snprintf(buf, sizeof(buf), "%02X", value);
			return buf;
		}

		std::string BuildSkillSuffix(const unsigned char* skillCodes, std::size_t count)
		{
			std::ostringstream oss;
			oss << "skills";
			std::size_t emitted = 0;
			for (std::size_t i = 0; i < count; ++i)
			{
				if (skillCodes[i] == 0)
					break;
				if (emitted >= 4)
				{
					oss << "_plus" << (count - emitted);
					break;
				}
				const unsigned skillIndex = skillCodes[i];
				const char* rawName = SkillIndexToName(skillIndex);
				const std::string skillName = rawName ? SanitizeToken(rawName) : std::string{};
				if (!skillName.empty() && skillName != "xxxxxxxxxxxxx")
					oss << "_" << skillName;
				else
					oss << "_skill";
				oss << "_idx" << HexIndex(skillIndex);
				++emitted;
			}
			return emitted > 0 ? oss.str() : std::string{};
		}

		std::string BuildItemSuffix(const std::vector<int>& itemCodes)
		{
			const int itemCount = static_cast<int>(itemCodes.size());
			if (itemCount <= 0)
				return {};

			std::ostringstream oss;
			oss << "items";
			const int limit = std::min(itemCount, 4);
			for (int i = 0; i < limit; ++i)
			{
				if (itemCodes[i] < 0)
					oss << "_none";
				else
					oss << "_idx" << HexIndex(itemCodes[i]);
			}
			if (itemCount > limit)
				oss << "_plus" << (itemCount - limit);
			return oss.str();
		}

		std::string BuildJobSuffix(std::uint32_t jobBits)
		{
			if (jobBits == 0)
				return {};

			std::ostringstream oss;
			oss << "jobs";
			bool found = false;
			for (std::uint32_t bit = 1; bit <= 0x0400; bit <<= 1)
			{
				if ((jobBits & bit) == 0)
					continue;
				if (const char* name = JobBitToName(bit))
				{
					oss << "_" << name;
					found = true;
				}
			}
			if (!found)
			{
				char buf[16];
				std::snprintf(buf, sizeof(buf), "jobs_%08X", jobBits);
				return buf;
			}
			return oss.str();
		}

		std::string BuildMapSuffix(std::uint32_t state, int mapPosition)
		{
			// Legacy loader defaults skill entries to both field/village (=3),
			// so omit that common case to keep names readable.
			if (mapPosition == 0 || (state == 0x150 && mapPosition == 3))
				return {};

			switch (mapPosition)
			{
				case 1: return "map_village";
				case 2: return "map_field";
				case 3: return "map_all";
				default:
				{
					char buf[24];
					std::snprintf(buf, sizeof(buf), "map_%d", mapPosition);
					return buf;
				}
			}
		}

		std::string BuildClipName(
			std::uint32_t state,
			const char* stateName,
			const std::string& weaponClipName,
			const unsigned char* skillCodes,
			std::size_t skillCodeCount,
			const std::vector<int>& itemCodes,
			std::uint32_t jobBits,
			int mapPosition,
			int motionFrame,
			int entryIndex)
		{
			std::vector<std::string> parts;

			if (state == 0x150)
			{
				const std::string skillSuffix = BuildSkillSuffix(skillCodes, skillCodeCount);
				parts.push_back(skillSuffix.empty() ? "skill" : skillSuffix);
			}
			else if (!weaponClipName.empty())
			{
				parts.push_back(weaponClipName);
			}
			else if (stateName)
			{
				parts.push_back(stateName);
			}
			else
			{
				char buf[24];
				std::snprintf(buf, sizeof(buf), "state_%08X", state);
				parts.push_back(buf);
			}

			if (const std::string itemSuffix = BuildItemSuffix(itemCodes); !itemSuffix.empty())
				parts.push_back(itemSuffix);

			if (const std::string jobSuffix = BuildJobSuffix(jobBits); !jobSuffix.empty())
				parts.push_back(jobSuffix);

			if (const std::string mapSuffix = BuildMapSuffix(state, mapPosition); !mapSuffix.empty())
				parts.push_back(mapSuffix);

			{
				char buf[24];
				std::snprintf(buf, sizeof(buf), "mf%02d", std::max(motionFrame, 0));
				parts.push_back(buf);
			}

			{
				char buf[24];
				std::snprintf(buf, sizeof(buf), "entry%03d", std::max(entryIndex, 0));
				parts.push_back(buf);
			}

			std::ostringstream oss;
			for (std::size_t i = 0; i < parts.size(); ++i)
			{
				if (i != 0)
					oss << "__";
				oss << parts[i];
			}
			return oss.str();
		}
	}

	const char* StateToName(std::uint32_t state)
	{
		switch (state)
		{
			// Base locomotion / combat states (shared by players, NPCs and monsters)
			case 0x40:  return "stand";
			case 0x50:  return "walk";
			case 0x60:  return "run";
			case 0x80:  return "falldown";
			case 0x100: return "attack";
			case 0x110: return "damage";
			case 0x120: return "dead";
			case 0x130: return "sometime";
			case 0x140: return "eat";
			case 0x150: return "skill";
			case 0x170: return "fallstand";
			case 0x180: return "falldamage";
			case 0x200: return "restart";
			case 0x210: return "warp";
			case 0x220: return "yahoo";
			case 0x300: return "hammer";
			// Facial / dialogue states (primarily NPC animations)
			// CHRMOTION_STATE_TALK_BLANK = 0 is intentionally last to avoid
			// matching uninitialized entries — frame-range checks filter those out.
			case 0x400: return "talk_ar";
			case 0x410: return "talk_e";
			case 0x420: return "talk_oh";
			case 0x430: return "talk_eye";
			case 0x440: return "talk_smile";
			case 0x450: return "talk_grumble";
			case 0x460: return "talk_sorrow";
			case 0x470: return "talk_startled";
			case 0x480: return "talk_nature";
			case 0x490: return "talk_special";
			case 0x000: return "talk_blank";
			default:    return nullptr;
		}
	}

	// -------------------------------------------------------------------------
	// Weapon animation state helpers
	//
	// Player weapon stances are encoded as:
	//   Byte 3 (bits 24-31): 0x01  — player weapon animation category
	//   Byte 2 (bits 16-23): weapon type  (0x01=axe  0x02=claw  0x03=hammer
	//                                       0x04=mace 0x05=pike  0x06=sword
	//                                       0x07=sword2 0x08=twin 0x09=gun 0x0A=dual)
	//   Byte 1 (bits  8-15): stance variant number (1-90, matches sinXX decimal)
	//   Byte 0 (bits  0- 7): 0
	//
	// e.g. sinWS1|sin13 = 0x01060D00  ->  weapon=0x06=sword, variant=0x0D=13  ->  "sword_13"
	// -------------------------------------------------------------------------

	const char* WeaponTypeFromState(std::uint32_t state)
	{
		if ((state & 0xFF000000u) != 0x01000000u)
			return nullptr;

		switch ((state >> 16) & 0xFFu)
		{
			case 0x01: return "axe";
			case 0x02: return "claw";
			case 0x03: return "hammer";
			case 0x04: return "mace";
			case 0x05: return "pike";
			case 0x06: return "sword";
			case 0x07: return "sword2";
			case 0x08: return "twin";
			case 0x09: return "gun";
			case 0x0A: return "dual";
			default:   return nullptr;
		}
	}

	std::string WeaponStateToClipName(std::uint32_t state)
	{
		const char* wtype = WeaponTypeFromState(state);
		if (!wtype)
			return {};

		const unsigned variant = (state >> 8) & 0xFFu;
		char buf[32];
		std::snprintf(buf, sizeof(buf), "%s_%02u", wtype, variant);
		return buf;
	}

	const char* DetectWeaponTypeFromInx(const std::filesystem::path& inxPath)
	{
		constexpr std::size_t kExpectedSize     = 95268;
		constexpr std::size_t kMotionInfoOffset = 396;
		constexpr std::size_t kMotionEntrySize  = 172;
		constexpr std::size_t kMotionCountOff   = 396 + 512 * 172; // 88460

		std::ifstream f(inxPath, std::ios::binary | std::ios::ate);
		if (!f.is_open()) return nullptr;

		const auto fileSize = static_cast<std::size_t>(f.tellg());
		if (fileSize != kExpectedSize) return nullptr;

		std::vector<unsigned char> buf(fileSize);
		f.seekg(0);
		f.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(fileSize));

		auto readU32 = [&](std::size_t off) -> std::uint32_t
		{
			std::uint32_t v = 0;
			std::memcpy(&v, buf.data() + off, 4);
			return v;
		};

		const std::uint32_t motionCount = readU32(kMotionCountOff);
		if (motionCount == 0 || motionCount > 512) return nullptr;

		for (std::uint32_t i = 0; i < motionCount; ++i)
		{
			const std::size_t base  = kMotionInfoOffset + i * kMotionEntrySize;
			const std::uint32_t state = readU32(base + 0);
			const char* wtype = WeaponTypeFromState(state);
			if (wtype) return wtype;
		}
		return nullptr;
	}

	std::vector<AnimClip> ReadAnimClipsFromInx(const std::filesystem::path& inxPath)
	{
		// -------------------------------------------------------------------------
		// INX clip parser
		// The .inx is a raw binary dump of smMODELINFO (95268 bytes).
		// MotionInfo entries >= CHRMOTION_EXT(10) have StartFrame/EndFrame shuffled
		// using MotionKeyWord_1/2 (no external key needed — see MotionKeyWordDecode).
		// Frame numbers are in 30fps units.
		// -------------------------------------------------------------------------
		constexpr std::size_t kExpectedSize     = 95268;
		constexpr std::size_t kMotionInfoOffset = 396;
		constexpr std::size_t kMotionEntrySize  = 172;
		constexpr std::size_t kMotionCountOff   = 396 + 512 * 172; // 88460
		constexpr int         kChrmotionExt     = 10;

		std::vector<AnimClip> clips;

		std::ifstream f(inxPath, std::ios::binary | std::ios::ate);
		if (!f.is_open()) return clips;

		const auto fileSize = static_cast<std::size_t>(f.tellg());
		if (fileSize != kExpectedSize) return clips;

		std::vector<unsigned char> buf(fileSize);
		f.seekg(0);
		f.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(fileSize));

		auto readU32 = [&](std::size_t off) -> std::uint32_t
		{
			std::uint32_t v = 0;
			std::memcpy(&v, buf.data() + off, 4);
			return v;
		};

		const std::uint32_t motionCount = readU32(kMotionCountOff);
		if (motionCount > 512) return clips;

		// The same 104-byte field stores BYTE[104] in the older client and
		// WORD[52] in the newer one. Decide once per INX, including short lists
		// like {0, 1} that are ambiguous in isolation. Prefer BYTE if uncertain.
		bool wideItems = false;
		for (std::uint32_t i = kChrmotionExt; i < motionCount; ++i)
		{
			const auto base = kMotionInfoOffset + i * kMotionEntrySize;
			const auto count = readU32(base + 36);
			if (count > 52) { wideItems = false; break; }
			const auto* data = buf.data() + base + 40;
			bool plausible = true;
			for (std::uint32_t k = 0; k < count; ++k)
			{
				const int index = data[2*k] | (data[2*k + 1] << 8);
				if (index >= 2000 && index != 0xffff) plausible = false; // MAX_ITEM
				if (2*k >= count && index > 0 && index < 2000) wideItems = true;
			}
			if (!plausible) { wideItems = false; break; }
		}

		for (std::uint32_t i = 0; i < motionCount; ++i)
		{
			const std::size_t base = kMotionInfoOffset + i * kMotionEntrySize;
			const std::uint32_t state       = readU32(base + 0);
			std::uint32_t kw1               = readU32(base + 4);
			std::uint32_t startFrame        = readU32(base + 8);
			std::uint32_t kw2               = readU32(base + 12);
			std::uint32_t endFrame          = readU32(base + 16);
			const int      itemCodeCount    = static_cast<int>(readU32(base + 36));
			const unsigned char* itemCodes  = buf.data() + base + 40;
			const std::uint32_t jobBits     = readU32(base + 144);
			const unsigned char* skillCodes = buf.data() + base + 148;
			const int      mapPosition      = static_cast<int>(readU32(base + 156));
			const std::uint32_t repeat      = readU32(base + 160);
			const int      motionFrame      = static_cast<int>(readU32(base + 168));

			// Decode shuffled StartFrame/EndFrame (MotionKeyWordDecode, fileread.cpp:6681).
			// Applies only to entries >= CHRMOTION_EXT.
			if (static_cast<int>(i) >= kChrmotionExt)
			{
				if (kw1 || startFrame)
				{
					startFrame =
						((startFrame & 0x000000ffu) << 24) |
						 (startFrame & 0x00ff0000u) |
						((kw1        & 0x00ff0000u) >> 8) |
						 (kw1        & 0x000000ffu);
				}
				if (kw2 || endFrame)
				{
					endFrame =
						((kw2      & 0x00ff0000u) << 8)  |
						((kw2      & 0x000000ffu) << 16) |
						((endFrame & 0x00ff0000u) >> 8)  |
						 (endFrame & 0x000000ffu);
				}
			}

			if (startFrame == 0 && endFrame == 0) continue;
			if (endFrame <= startFrame) continue;

			// Resolve clip name: try base state first, then weapon stance.
			const char* name = StateToName(state);
			std::string weaponClipName;  // must outlive the 'name' pointer below
			if (!name)
			{
				weaponClipName = WeaponStateToClipName(state);
				if (!weaponClipName.empty())
					name = weaponClipName.c_str();
			}
			if (!name && weaponClipName.empty() && state != 0x150) continue;

			AnimClip clip;
			if (itemCodeCount > 0 && itemCodeCount <= (wideItems ? 52 : 104))
			{
				for (int k = 0; k < itemCodeCount; ++k)
				{
					const int index = wideItems ? (itemCodes[2*k] | (itemCodes[2*k + 1] << 8)) : itemCodes[k];
					clip.ItemIndices.push_back(index == (wideItems ? 0xffff : 0xff) ? -1 : index);
				}
			}
			clip.Name          = BuildClipName(
				state,
				name,
				weaponClipName,
				skillCodes,
				8,
				clip.ItemIndices,
				jobBits,
				mapPosition,
				motionFrame,
				static_cast<int>(i));
			clip.StartSec      = static_cast<float>(startFrame) / 30.0f;
			clip.EndSec        = static_cast<float>(endFrame)   / 30.0f;
			clip.Loop          = (repeat != 0);
			for (std::size_t slot = 0; slot < clip.EventTicks.size(); ++slot)
				clip.EventTicks[slot] = readU32(base + 20 + 4 * slot);
			clip.MotionFileIdx = motionFrame;
			clip.State         = state;
			clip.EntryIndex    = static_cast<int>(i);
			clips.push_back(std::move(clip));
		}

		return clips;
	}

	std::filesystem::path FindInxNear(const std::filesystem::path& bonePath)
	{
		const std::filesystem::path dir  = bonePath.parent_path();
		const std::string           stem = bonePath.stem().string();

		// Try stem variants: strip "-skin-temp", "-skin", "-ani" suffixes to get base name.
		std::string baseStem = stem;
		for (const char* suffix : {"-skin-temp", "-skin", "-ani", "-boss-skin-temp", "-boss-skin"})
		{
			const std::string s(suffix);
			if (baseStem.size() > s.size() &&
				baseStem.substr(baseStem.size() - s.size()) == s)
			{
				baseStem = baseStem.substr(0, baseStem.size() - s.size());
				break;
			}
		}

		// Exact base name match first.
		std::filesystem::path candidate = dir / (baseStem + ".inx");
		if (std::filesystem::exists(candidate)) return candidate;

		// Any .inx in the directory (prefer non-boss).
		std::filesystem::path fallback;
		for (const auto& entry : std::filesystem::directory_iterator(dir))
		{
			if (entry.path().extension() == ".inx")
			{
				const std::string s = entry.path().stem().string();
				if (s.find("boss") == std::string::npos)
					return entry.path();
				if (fallback.empty())
					fallback = entry.path();
			}
		}
		return fallback;
	}
}
