#include "LoadedScene.h"
#include "legacy_loader/AnimationLoader.h"
#include "legacy_loader/LegacyFormats.h"
#include "legacy_loader/PathResolver.h"
#include "legacy_loader/LegacyAssetLoader.h"
#include "writer/TinyGltfWriter.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <string>
#include <vector>

namespace
{
	// -------------------------------------------------------------------------
	// Wall/cube debug helpers (unchanged)
	// -------------------------------------------------------------------------

	void FillRect(std::vector<unsigned char>& pixels, int width, int x0, int y0, int x1, int y1, unsigned char r, unsigned char g, unsigned char b)
	{
		for (int y = y0; y < y1; ++y)
		{
			for (int x = x0; x < x1; ++x)
			{
				const std::size_t offset = static_cast<std::size_t>((y * width + x) * 4);
				pixels[offset + 0] = r;
				pixels[offset + 1] = g;
				pixels[offset + 2] = b;
				pixels[offset + 3] = 255;
			}
		}
	}

	AssetExporter::LoadedTexture CreateWallTexture()
	{
		AssetExporter::LoadedTexture texture;
		texture.Name = "wall_debug";
		texture.SourcePath = "__generated__/wall_debug";
		texture.MimeType = "image/png";
		texture.Width = 256;
		texture.Height = 256;
		texture.Components = 4;
		texture.Pixels.resize(static_cast<std::size_t>(texture.Width * texture.Height * 4), 255);

		for (std::size_t offset = 0; offset < texture.Pixels.size(); offset += 4)
		{
			texture.Pixels[offset + 0] = 240;
			texture.Pixels[offset + 1] = 240;
			texture.Pixels[offset + 2] = 240;
			texture.Pixels[offset + 3] = 255;
		}

		FillRect(texture.Pixels, texture.Width, 0, 0, 256, 12, 220, 60, 60);
		FillRect(texture.Pixels, texture.Width, 0, 244, 256, 256, 220, 60, 60);
		FillRect(texture.Pixels, texture.Width, 0, 0, 12, 256, 220, 60, 60);
		FillRect(texture.Pixels, texture.Width, 244, 0, 256, 256, 220, 60, 60);

		FillRect(texture.Pixels, texture.Width, 24, 40, 40, 196, 25, 25, 25);
		FillRect(texture.Pixels, texture.Width, 72, 40, 88, 196, 25, 25, 25);
		FillRect(texture.Pixels, texture.Width, 40, 148, 56, 212, 25, 25, 25);
		FillRect(texture.Pixels, texture.Width, 56, 164, 72, 212, 25, 25, 25);

		FillRect(texture.Pixels, texture.Width, 104, 40, 120, 196, 25, 25, 25);
		FillRect(texture.Pixels, texture.Width, 152, 40, 168, 196, 25, 25, 25);
		FillRect(texture.Pixels, texture.Width, 120, 40, 152, 56, 25, 25, 25);
		FillRect(texture.Pixels, texture.Width, 120, 108, 152, 124, 25, 25, 25);

		FillRect(texture.Pixels, texture.Width, 184, 40, 200, 196, 25, 25, 25);
		FillRect(texture.Pixels, texture.Width, 184, 180, 224, 196, 25, 25, 25);

		FillRect(texture.Pixels, texture.Width, 224, 40, 240, 196, 25, 25, 25);
		FillRect(texture.Pixels, texture.Width, 224, 180, 248, 196, 25, 25, 25);

		return texture;
	}

	void AppendFace(
		AssetExporter::LoadedPrimitive& primitive,
		const std::array<std::array<float, 3>, 4>& positions,
		const std::array<float, 3>& normal)
	{
		static constexpr float kFaceUVs[4][2] =
		{
			{ 0.0f, 0.0f },
			{ 1.0f, 0.0f },
			{ 1.0f, 1.0f },
			{ 0.0f, 1.0f },
		};

		const unsigned int baseIndex = static_cast<unsigned int>(primitive.Positions.size() / 3);
		for (std::size_t index = 0; index < positions.size(); ++index)
		{
			primitive.Positions.push_back(positions[index][0]);
			primitive.Positions.push_back(positions[index][1]);
			primitive.Positions.push_back(positions[index][2]);

			primitive.Normals.push_back(normal[0]);
			primitive.Normals.push_back(normal[1]);
			primitive.Normals.push_back(normal[2]);

			primitive.TexCoords0.push_back(kFaceUVs[index][0]);
			primitive.TexCoords0.push_back(kFaceUVs[index][1]);
		}

		primitive.Indices.push_back(baseIndex + 0);
		primitive.Indices.push_back(baseIndex + 1);
		primitive.Indices.push_back(baseIndex + 2);
		primitive.Indices.push_back(baseIndex + 0);
		primitive.Indices.push_back(baseIndex + 2);
		primitive.Indices.push_back(baseIndex + 3);
	}

	AssetExporter::LoadedScene CreateWallCubeScene()
	{
		AssetExporter::LoadedScene scene;
		scene.Name = "WallCube";
		scene.Textures.push_back(CreateWallTexture());

		AssetExporter::LoadedMaterial material;
		material.Name = "wall_cube";
		material.BaseColorTextureIndex = 0;
		scene.Materials.push_back(material);

		AssetExporter::LoadedPrimitive primitive;
		primitive.MaterialIndex = 0;

		AppendFace(primitive, {{{-1.0f, -1.0f,  1.0f}, { 1.0f, -1.0f,  1.0f}, { 1.0f,  1.0f,  1.0f}, {-1.0f,  1.0f,  1.0f}}}, {{ 0.0f,  0.0f,  1.0f}});
		AppendFace(primitive, {{{ 1.0f, -1.0f, -1.0f}, {-1.0f, -1.0f, -1.0f}, {-1.0f,  1.0f, -1.0f}, { 1.0f,  1.0f, -1.0f}}}, {{ 0.0f,  0.0f, -1.0f}});
		AppendFace(primitive, {{{-1.0f, -1.0f, -1.0f}, {-1.0f, -1.0f,  1.0f}, {-1.0f,  1.0f,  1.0f}, {-1.0f,  1.0f, -1.0f}}}, {{-1.0f,  0.0f,  0.0f}});
		AppendFace(primitive, {{{ 1.0f, -1.0f,  1.0f}, { 1.0f, -1.0f, -1.0f}, { 1.0f,  1.0f, -1.0f}, { 1.0f,  1.0f,  1.0f}}}, {{ 1.0f,  0.0f,  0.0f}});
		AppendFace(primitive, {{{-1.0f,  1.0f,  1.0f}, { 1.0f,  1.0f,  1.0f}, { 1.0f,  1.0f, -1.0f}, {-1.0f,  1.0f, -1.0f}}}, {{ 0.0f,  1.0f,  0.0f}});
		AppendFace(primitive, {{{-1.0f, -1.0f, -1.0f}, { 1.0f, -1.0f, -1.0f}, { 1.0f, -1.0f,  1.0f}, {-1.0f, -1.0f,  1.0f}}}, {{ 0.0f, -1.0f,  0.0f}});

		AssetExporter::LoadedMesh mesh;
		mesh.Name = "WallCubeMesh";
		mesh.Primitives.push_back(std::move(primitive));
		scene.Meshes.push_back(std::move(mesh));

		AssetExporter::LoadedNode node;
		node.Name = "WallCube";
		node.MeshIndex = 0;
		scene.Nodes.push_back(std::move(node));

		return scene;
	}

	// -------------------------------------------------------------------------
	// CLI helpers
	// -------------------------------------------------------------------------

	bool ReadArgument(int argc, char** argv, const char* name, std::string& value)
	{
		for (int i = 1; i + 1 < argc; ++i)
		{
			if (std::string(argv[i]) == name)
			{
				value = argv[i + 1];
				return true;
			}
		}
		return false;
	}

	bool HasFlag(int argc, char** argv, const char* name)
	{
		for (int i = 1; i < argc; ++i)
		{
			if (std::string(argv[i]) == name)
				return true;
		}
		return false;
	}

	int ReadIntArgument(int argc, char** argv, const char* name, int fallbackValue)
	{
		std::string rawValue;
		if (!ReadArgument(argc, argv, name, rawValue))
			return fallbackValue;
		try { return std::stoi(rawValue); }
		catch (...) { return fallbackValue; }
	}

	// -------------------------------------------------------------------------
	// Player batch export
	// -------------------------------------------------------------------------

	// Class definitions (class numbers 1-11, index = classNum - 1).
	// ArmorPrefix: prefix of armor INX/INI files (e.g. "B" -> B001.inx, B002.inx ...).
	// HeadPrefix:  prefix of head INF/INX files (e.g. "tmh-b" -> tmh-b01.inf ...).
	// Name:        human-readable class name used as output directory.
	struct ClassInfo
	{
		const char* Name;
		const char* ArmorPrefix;
		const char* HeadPrefix;
	};

	// Sourced from playmodel.h szArmorNumFile and szModel_*FaceName arrays.
	//  1=Fighter      2=Mechanician  3=Pikeman   4=Archer     5=Assassin
	//  6=Martial      7=Knight       8=Atalanta  9=Priestess  10=Magician  11=Shaman
	static const ClassInfo kClassInfos[11] =
	{
		{ "fighter",     "B",  "tmh-b"  },   //  1  B001.inx  tmh-b*.inf
		{ "mechanician", "A",  "tmh-a"  },   //  2  A001.inx  tmh-a*.inf
		{ "pikeman",     "C",  "tmh-c"  },   //  3  C001.inx  tmh-c*.inf
		{ "archer",      "D",  "tfh-d"  },   //  4  D001.inx  tfh-D*.inf (case-insensitive)
		{ "assassin",    "E",  "tfh-e"  },   //  5  E001.inx  tfh-e*.inf
		{ "martial",     "F",  "tfh-f"  },   //  6  F001.inx  tfh-f*.inf
		{ "knight",      "mA", "mmh-a"  },   //  7  mA001.inx Mmh-A*.inf
		{ "atalanta",    "mB", "mfh-b"  },   //  8  mB001.inx Mfh-B*.inf
		{ "priestess",   "mC", "mfh-c"  },   //  9  mC001.inx Mfh-C*.inf
		{ "magician",    "mD", "mmh-d"  },   // 10  mD001.inx Mmh-D*.inf
		{ "shaman",      "mE", "mmh-e"  },   // 11  mE001.inx Mmh-e*.inf (estimated)
	};

	static std::string StrToLower(std::string s)
	{
		std::transform(s.begin(), s.end(), s.begin(),
			[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return s;
	}

	// -------------------------------------------------------------------------
	// Bip auto-detection: scan M?Bip.inx files to find the bone SMB for a class.
	//
	// Player armor INX files have empty szMotionFile — the shared skeleton is
	// defined in the M?Bip.inx master files in the same directory.
	// Each M?Bip.inx has szModelFile (representative body mesh) and
	// szMotionFile (the shared .smb skeleton).
	//
	// Given an armor prefix (e.g. "B" for fighter), we determine the body family
	// (tmb/tfb/mmb/mfb) and match against each Bip's model stem.
	// Exact match (same class letter): highest priority.
	// Family match (same gender/race): fallback (e.g. fighter B uses mechanician A's skeleton).
	//
	// Returns the resolved absolute path to the .smb file, or empty on failure.
	// outMotionInxPath receives the corresponding Bip .inx path for animation clip names.
	// outBipStem receives the Bip file stem without "Bip" suffix (e.g. "M1" from "M1Bip.inx").
	// -------------------------------------------------------------------------
	static std::filesystem::path FindBoneSmb(
		const std::filesystem::path& dir,
		const std::string& armorPrefix,
		std::filesystem::path& outMotionInxPath,
		std::string& outBipStem)
	{
		outMotionInxPath.clear();
		outBipStem.clear();

		// Determine the body mesh family prefix and class letter from armor prefix.
		// Single-letter A/B/C = male Tempskron (tmb), D/E/F = female Tempskron (tfb)
		// Two-letter mA/mD/mE = male Morion (mmb), mB/mC = female Morion (mfb)
		const std::string lp = StrToLower(armorPrefix);
		std::string bodyFamily;
		char classLetter = 0;

		if (lp.size() == 1)
		{
			classLetter = lp[0];
			if (classLetter >= 'a' && classLetter <= 'c') bodyFamily = "tmb";
			else if (classLetter >= 'd' && classLetter <= 'f') bodyFamily = "tfb";
		}
		else if (lp.size() == 2 && lp[0] == 'm')
		{
			classLetter = lp[1];
			if (classLetter == 'a' || classLetter == 'd' || classLetter == 'e') bodyFamily = "mmb";
			else if (classLetter == 'b' || classLetter == 'c') bodyFamily = "mfb";
		}

		if (bodyFamily.empty() || classLetter == 0)
			return {};

		// exactPattern: family + class letter (e.g. "tmbb" for fighter B)
		const std::string exactPattern  = bodyFamily + classLetter;
		const std::string familyPattern = bodyFamily;

		std::filesystem::path bestExact, bestFamily;
		std::filesystem::path bestExactInx, bestFamilyInx;
		std::string bestExactStem, bestFamilyStem;

		if (!std::filesystem::exists(dir))
			return {};

		constexpr std::size_t kFullModelInfoSize = 95268;

		for (const auto& entry : std::filesystem::directory_iterator(dir))
		{
			if (!entry.is_regular_file()) continue;
			if (StrToLower(entry.path().extension().string()) != ".inx") continue;

			// Must have "bip" in the stem (case-insensitive) to be a Bip master file.
			const std::string stem = StrToLower(entry.path().stem().string());
			if (stem.find("bip") == std::string::npos) continue;

			// Must be a full smMODELINFO INX (95268 bytes).
			std::error_code ec;
			const auto fsize = std::filesystem::file_size(entry.path(), ec);
			if (ec || fsize != kFullModelInfoSize) continue;

			// Read szModelFile (offset 0) and szMotionFile (offset 64).
			std::ifstream f(entry.path(), std::ios::binary);
			if (!f.is_open()) continue;
			char szModel[64] = {}, szMotion[64] = {};
			f.read(szModel, 64);
			f.read(szMotion, 64);

			if (!szModel[0] || !szMotion[0]) continue;

			// Resolve the SMB: just the filename component of szMotion, in the same dir.
			std::string motionStr(szMotion);
			const size_t motionSep = motionStr.find_last_of("/\\");
			std::string motionFilename = (motionSep != std::string::npos) ? motionStr.substr(motionSep + 1) : motionStr;
			const size_t motionDot = motionFilename.rfind('.');
			const std::string smbFilename = (motionDot != std::string::npos ? motionFilename.substr(0, motionDot) : motionFilename) + ".smb";
			const std::filesystem::path smbPath = dir / smbFilename;
			if (!std::filesystem::exists(smbPath)) continue;

			// Extract Bip stem (e.g. "M1Bip" -> "M1", "M6bip" -> "M6")
			std::string bipStem = entry.path().stem().string();
			const std::string lBipStem = StrToLower(bipStem);
			if (lBipStem.size() >= 3 && lBipStem.substr(lBipStem.size() - 3) == "bip")
				bipStem = bipStem.substr(0, bipStem.size() - 3);

			// Compare model stem against our patterns (case-insensitive).
			std::string modelStr(szModel);
			const size_t modelSep = modelStr.find_last_of("/\\");
			std::string modelFilename = (modelSep != std::string::npos) ? modelStr.substr(modelSep + 1) : modelStr;
			const size_t modelDot = modelFilename.rfind('.');
			if (modelDot != std::string::npos) modelFilename = modelFilename.substr(0, modelDot);
			const std::string modelStem = StrToLower(modelFilename);

			if (bestExact.empty() && modelStem.find(exactPattern) != std::string::npos)
			{
				bestExact    = smbPath;
				bestExactInx = entry.path();
				bestExactStem = bipStem;
			}
			if (bestFamily.empty() && modelStem.find(familyPattern) != std::string::npos)
			{
				bestFamily    = smbPath;
				bestFamilyInx = entry.path();
				bestFamilyStem = bipStem;
			}
		}

		if (!bestExact.empty())
		{
			outMotionInxPath = bestExactInx;
			outBipStem = bestExactStem;
			return bestExact;
		}
		if (!bestFamily.empty())
		{
			outMotionInxPath = bestFamilyInx;
			outBipStem = bestFamilyStem;
			return bestFamily;
		}
		return {};
	}

	// Scan inputDir for additional weapon/stance motion SMB files.
	// Pattern: {bipStem}-motion{N}.smb  (e.g. M1-motion1.smb given bipStem="M1")
	static std::vector<std::filesystem::path> CollectMotionFiles(
		const std::filesystem::path& dir,
		const std::string& bipStem)
	{
		if (bipStem.empty() || !std::filesystem::exists(dir))
			return {};

		const std::string lp = StrToLower(bipStem) + "-motion";
		std::vector<std::filesystem::path> result;

		for (const auto& entry : std::filesystem::directory_iterator(dir))
		{
			if (!entry.is_regular_file()) continue;
			if (StrToLower(entry.path().extension().string()) != ".smb") continue;
			const std::string stem = StrToLower(entry.path().stem().string());
			if (stem.rfind(lp, 0) == 0)
				result.push_back(entry.path());
		}

		std::sort(result.begin(), result.end());
		return result;
	}

	// Scan inputDir for armor body files matching the class prefix.
	// Standard armors: {prefix}{NNN}.inx/.ini
	// Costume armors:  C{prefix}{NNN}.inx/.ini
	// Deduplicates by lowercase stem; prefers .inx over .ini.
	static std::vector<std::filesystem::path> CollectBodyFiles(
		const std::filesystem::path& dir, const std::string& armorPrefix)
	{
		const std::string lp  = StrToLower(armorPrefix);
		const std::string clp = "c" + lp;

		std::set<std::string> seen;
		std::vector<std::filesystem::path> result;

		if (!std::filesystem::exists(dir)) return result;

		for (const auto& entry : std::filesystem::directory_iterator(dir))
		{
			if (!entry.is_regular_file()) continue;
			const std::string ext = StrToLower(entry.path().extension().string());
			if (ext != ".inx" && ext != ".ini") continue;

			const std::string stem = StrToLower(entry.path().stem().string());

			auto matchesPrefix = [&](const std::string& s, const std::string& p) -> bool
			{
				if (s.size() <= p.size()) return false;
				if (s.rfind(p, 0) != 0) return false;
				return std::isdigit(static_cast<unsigned char>(s[p.size()]));
			};

			if (!matchesPrefix(stem, lp) && !matchesPrefix(stem, clp)) continue;
			if (seen.count(stem)) continue;
			seen.insert(stem);

			const std::filesystem::path inxPath = dir / (entry.path().stem().string() + ".inx");
			result.push_back(std::filesystem::exists(inxPath) ? inxPath : entry.path());
		}

		std::sort(result.begin(), result.end());
		return result;
	}

	// Scan inputDir for head/face INF files matching the class head prefix.
	static std::vector<std::filesystem::path> CollectHeadFiles(
		const std::filesystem::path& dir, const std::string& headPrefix)
	{
		const std::string lp = StrToLower(headPrefix);

		std::vector<std::filesystem::path> result;

		if (!std::filesystem::exists(dir)) return result;

		for (const auto& entry : std::filesystem::directory_iterator(dir))
		{
			if (!entry.is_regular_file()) continue;
			const std::string ext = StrToLower(entry.path().extension().string());
			if (ext != ".inf" && ext != ".inx") continue;
			if (AssetExporter::PreferHeadInx(entry.path()) != entry.path()) continue;

			const std::string stem = StrToLower(entry.path().stem().string());

			if (stem.size() <= lp.size()) continue;
			if (stem.rfind(lp, 0) != 0) continue;
			if (!std::isdigit(static_cast<unsigned char>(stem[lp.size()]))) continue;

			result.push_back(entry.path());
		}

		std::sort(result.begin(), result.end());
		return result;
	}

	// Load one asset and write to GLB.
	// stripAnimations: clear animation data before writing (for body/head mesh-only exports).
	// stripMeshes:     clear mesh data before writing (for skeleton-only exports).
	static bool ExportAssetToGlb(
		const std::filesystem::path& inputPath,
		const std::filesystem::path& outputPath,
		std::string& error,
		const AssetExporter::LegacyAssetLoadOptions& options = {},
		bool stripAnimations = false,
		bool stripMeshes = false)
	{
		AssetExporter::LegacyAssetLoader loader;
		AssetExporter::LoadedScene scene;
		if (!loader.Load(inputPath, scene, error, options))
			return false;

		if (stripAnimations)
			scene.Animations.clear();

		if (stripMeshes)
		{
			scene.Meshes.clear();
			scene.Textures.clear();
			scene.Materials.clear();
			for (auto& node : scene.Nodes)
				node.MeshIndex = -1;
		}

		AssetExporter::TinyGltfWriter writer;
		return writer.Write(scene, outputPath, error);
	}

	static int RunPlayerExport(int argc, char** argv, AssetExporter::LegacyAssetLoadOptions exportOptions)
	{
		std::string inputPathValue, outputPathValue, classValue;
		std::string onlyBody, onlyHead;

		const bool hasInputPath  = ReadArgument(argc, argv, "--input-path",  inputPathValue);
		const bool hasOutputPath = ReadArgument(argc, argv, "--output-path", outputPathValue);
		const bool hasClass      = ReadArgument(argc, argv, "--class",       classValue);

		if (!hasInputPath || !hasOutputPath || !hasClass)
		{
			std::cerr << "Player export usage:\n";
			std::cerr << "  AssetExporter --player --input-path <char\\tmABCD> --class <1-11> --output-path <outdir>\n";
			std::cerr << "  Optional: --only-body <file.inx>   export only this armor (skips heads)\n";
			std::cerr << "  Optional: --only-head <file.inf>   export only this head  (skips bodies)\n";
			std::cerr << "  Optional: --bones <file.smb>       override auto-detected bone SMB\n";
			std::cerr << "  Optional: --no-skeleton            skip skeleton/base.glb export\n";
			std::cerr << "  Optional: --no-motion-sets         skip skeleton/weapon/ GLB exports\n";
			std::cerr << "\n";
			std::cerr << "Classes:\n";
			std::cerr << "   1=Fighter    2=Mechanician  3=Pikeman    4=Archer    5=Assassin\n";
			std::cerr << "   6=Martial    7=Knight       8=Atalanta   9=Priestess 10=Magician  11=Shaman\n";
			std::cerr << "\nOutput structure:\n";
			std::cerr << "  outdir/skeleton/base.glb              skeleton + base animations (no mesh)\n";
			std::cerr << "  outdir/skeleton/weapon/sword.glb      sword clips: sword_01 sword_13 ...\n";
			std::cerr << "  outdir/skeleton/weapon/armed_NN.glb   numbered weapon motion sets\n";
			std::cerr << "  outdir/body/B001.glb                  armor mesh + skin (no animations)\n";
			std::cerr << "  outdir/head/tmh-b01.glb               head  mesh + skin (no animations)\n";
			return 1;
		}

		int classNum = 0;
		try { classNum = std::stoi(classValue); } catch (...) {}
		if (classNum < 1 || classNum > 11)
		{
			std::cerr << "Invalid --class value '" << classValue << "'. Must be 1-11.\n";
			return 1;
		}

		ReadArgument(argc, argv, "--only-body", onlyBody);
		ReadArgument(argc, argv, "--only-head", onlyHead);

		const bool hasOnlyBody    = !onlyBody.empty();
		const bool hasOnlyHead    = !onlyHead.empty();
		const bool doExportBodies = hasOnlyBody || (!hasOnlyBody && !hasOnlyHead);
		const bool doExportHeads  = hasOnlyHead || (!hasOnlyBody && !hasOnlyHead);
		const bool doSkeleton     = !HasFlag(argc, argv, "--no-skeleton");
		const bool doMotionSets   = !HasFlag(argc, argv, "--no-motion-sets");

		const ClassInfo& cls      = kClassInfos[static_cast<std::size_t>(classNum) - 1];
		const std::filesystem::path inputDir  = inputPathValue;
		const std::filesystem::path outputDir = outputPathValue;

		if (hasOnlyBody && !std::filesystem::is_regular_file(inputDir / onlyBody))
		{
			std::cerr << "Body file not found: " << (inputDir / onlyBody).string() << "\n";
			return 2;
		}
		if (hasOnlyHead && !std::filesystem::is_regular_file(inputDir / onlyHead))
		{
			std::cerr << "Head file not found: " << (inputDir / onlyHead).string() << "\n";
			return 2;
		}

		std::cout << "Player export: class " << classNum << " (" << cls.Name << ")\n";
		std::cout << "  Input:  " << inputDir.string()  << "\n";
		std::cout << "  Output: " << outputDir.string() << "\n";

		// ------------------------------------------------------------------
		// Bone SMB auto-detection (or manual override via --bones).
		// ------------------------------------------------------------------
		std::filesystem::path boneSmbPath;
		std::filesystem::path motionInxPath;
		std::string bipStem;

		std::string bonesOverride;
		if (ReadArgument(argc, argv, "--bones", bonesOverride) && !bonesOverride.empty())
		{
			boneSmbPath = bonesOverride;
			if (!std::filesystem::exists(boneSmbPath))
				std::cerr << "  [warn] --bones file not found: " << boneSmbPath.string() << "\n";
			else
				std::cout << "  Bones: " << boneSmbPath.filename().string() << " (manual)\n";
		}
		else
		{
			// Knight and Atalanta share skeletons across families. Prefer the
			// explicit motion link before trying a filename-based guess.
			const auto representative = inputDir / (hasOnlyBody ? onlyBody : hasOnlyHead ? onlyHead :
				std::string(cls.ArmorPrefix) + "001.inx");
			boneSmbPath = AssetExporter::ResolveMotionLink(AssetExporter::PreferHeadInx(representative), motionInxPath);
			if (boneSmbPath.empty())
				boneSmbPath = FindBoneSmb(inputDir, cls.ArmorPrefix, motionInxPath, bipStem);
			else
				bipStem = boneSmbPath.stem().string();
			if (boneSmbPath.empty())
			{
				std::cerr << "  [warn] No bone SMB found for class " << cls.Name
				          << " - export will have no skinning/animation\n";
				std::cerr << "  [warn] Use --bones <file.smb> to specify manually\n";
			}
			else
			{
				std::cout << "  Bones: " << boneSmbPath.filename().string();
				if (!motionInxPath.empty())
					std::cout << " (via " << motionInxPath.filename().string() << ")";
				if (!bipStem.empty())
					std::cout << " [bip=" << bipStem << "]";
				std::cout << "\n";
			}
		}

		// Load options shared by all exports.
		exportOptions.IncludeAllLods = HasFlag(argc, argv, "--all-lods");
		exportOptions.IncludeHiddenFaces = HasFlag(argc, argv, "--include-hidden");
		exportOptions.BoneFilePath      = boneSmbPath;
		exportOptions.MotionInxFilePath = motionInxPath;

		int baseMotionFrameMin = -1;
		int baseMotionFrameMax = -1;
		std::vector<int> extraMotionFrames;
		if (!motionInxPath.empty())
		{
			const std::vector<AssetExporter::AnimClip> motionIndexClips =
				AssetExporter::ReadAnimClipsFromInx(motionInxPath);

			for (const AssetExporter::AnimClip& clip : motionIndexClips)
			{
				if (clip.State == 0 || clip.MotionFileIdx < 0)
					continue;

				if (clip.State != 0x150)
				{
					if (baseMotionFrameMin < 0 || clip.MotionFileIdx < baseMotionFrameMin)
						baseMotionFrameMin = clip.MotionFileIdx;
					if (baseMotionFrameMax < 0 || clip.MotionFileIdx > baseMotionFrameMax)
						baseMotionFrameMax = clip.MotionFileIdx;
				}
			}

			if (baseMotionFrameMin >= 0 && baseMotionFrameMax >= baseMotionFrameMin)
			{
				std::set<int> uniqueExtraFrames;
				for (const AssetExporter::AnimClip& clip : motionIndexClips)
				{
					if (clip.MotionFileIdx > baseMotionFrameMax)
						uniqueExtraFrames.insert(clip.MotionFileIdx);
				}
				extraMotionFrames.assign(uniqueExtraFrames.begin(), uniqueExtraFrames.end());

				std::cout << "  Base motion frames: " << baseMotionFrameMin
				          << "-" << baseMotionFrameMax << "\n";
				if (!extraMotionFrames.empty())
				{
					std::cout << "  Extra motion frames:";
					for (int frame : extraMotionFrames)
						std::cout << " " << frame;
					std::cout << "\n";
				}
			}
		}

		int exported = 0, failed = 0;

		// ------------------------------------------------------------------
		// Collect body files early (needed for skeleton export even if
		// --only-head is given, so we can source the bone hierarchy).
		// ------------------------------------------------------------------
		std::vector<std::filesystem::path> bodyFiles;
		if (hasOnlyBody)
		{
			bodyFiles.push_back(inputDir / onlyBody);
		}
		else
		{
			bodyFiles = CollectBodyFiles(inputDir, cls.ArmorPrefix);
		}

		// ------------------------------------------------------------------
		// Skeleton export
		// Modular character pattern: skeleton/base.glb holds bones + animations.
		// Body and head GLBs hold mesh + skin but NO animations.
		// At runtime (e.g. Bevy), load base.glb for the AnimationPlayer, then
		// attach body/head meshes that share the same named joints.
		// ------------------------------------------------------------------
		if (doSkeleton && !boneSmbPath.empty())
		{
			const std::filesystem::path skelDir = outputDir / "skeleton";
			std::filesystem::create_directories(skelDir);

			// Use the first available body INX as a vehicle to get the bone hierarchy.
			// Then strip the mesh — only bones + animations remain.
			const std::filesystem::path* sourceBody = nullptr;
			if (!bodyFiles.empty())
				sourceBody = &bodyFiles.front();

			// Numbered standalone files are not ordered like the INX segments.
			// Use the merged SMB itself when it covers the complete motion table.
			bool splitMerged = false;
			if (doMotionSets && !extraMotionFrames.empty())
			{
				AssetExporter::LegacyDataFileHeader header{};
				std::ifstream stream(boneSmbPath, std::ios::binary);
				if (stream.read(reinterpret_cast<char*>(&header), sizeof(header)))
					splitMerged = header.TmFrameCounter >= extraMotionFrames.back() &&
						header.TmFrameCounter <= 32;
			}
			if (sourceBody)
			{
				const std::filesystem::path skelGlb = skelDir / "base.glb";
				std::string skelError;
				AssetExporter::LegacyAssetLoader loader;
				AssetExporter::LoadedScene skelScene;
				AssetExporter::LegacyAssetLoadOptions baseSkeletonOptions = exportOptions;
				if (!splitMerged && baseMotionFrameMin >= 0 && baseMotionFrameMax >= baseMotionFrameMin)
				{
					baseSkeletonOptions.MotionFileFilter    = baseMotionFrameMin;
					baseSkeletonOptions.MotionFileFilterMax = baseMotionFrameMax;
				}
				if (loader.Load(*sourceBody, skelScene, skelError, baseSkeletonOptions))
				{
					// Strip mesh data — keep only bones, skin, animations.
					skelScene.Meshes.clear();
					skelScene.Textures.clear();
					skelScene.Materials.clear();
					for (auto& node : skelScene.Nodes)
						node.MeshIndex = -1;

					AssetExporter::TinyGltfWriter writer;
					if (splitMerged)
					{
						const auto weaponDir = skelDir / "weapon";
						std::filesystem::create_directories(weaponDir);
						auto clips = std::move(skelScene.Animations);
						for (std::size_t i = 0; i < extraMotionFrames.size(); ++i)
						{
							const int segment = extraMotionFrames[i];
							skelScene.Animations.clear();
							for (auto& clip : clips)
								if (clip.MotionFileIndex == segment)
									skelScene.Animations.push_back(std::move(clip));
							char filename[32];
							std::snprintf(filename, sizeof(filename), "armed_%02d.glb", static_cast<int>(i + 1));
							if (skelScene.Animations.empty() || !writer.Write(skelScene, weaponDir / filename, skelError))
							{
								std::cerr << "  [skel] FAILED " << filename << ": "
								          << (skelScene.Animations.empty() ? "empty motion segment" : skelError) << "\n";
								++failed;
								continue;
							}
							std::cout << "  [skel] " << filename << " <- MotionFrame " << segment
							          << " (" << skelScene.Animations.size() << " clips)\n";
							++exported;
						}
						skelScene.Animations.clear();
						for (auto& clip : clips)
							if (clip.MotionFileIndex >= baseMotionFrameMin && clip.MotionFileIndex <= baseMotionFrameMax)
								skelScene.Animations.push_back(std::move(clip));
					}
					if (writer.Write(skelScene, skelGlb, skelError))
					{
						std::cout << "  [skel] base.glb ("
						          << skelScene.SkinJointNodeIndices.size() << " bones, "
						          << skelScene.Animations.size() << " clips)\n";
						++exported;
					}
					else
					{
						std::cerr << "  [skel] FAILED base.glb: " << skelError << "\n";
						++failed;
					}
				}
				else
				{
					std::cerr << "  [skel] FAILED base.glb: " << skelError << "\n";
					++failed;
				}
			}
			else
			{
				std::cerr << "  [skel] Skipping base.glb (no body source file available)\n";
			}

			// ------------------------------------------------------------------
			// Weapon stance / motion set exports
			// Each {bipStem}-motionN.smb is a separate animation set for one weapon type.
			//
			// If a companion {stem}.inx exists alongside the SMB, it splits the timeline
			// into named clips and identifies the weapon type for the output filename.
			// Output: skeleton/weapon/{type}.glb  (e.g. skeleton/weapon/sword.glb)
			// Fallback when no INX: skeleton/weapon/motion_NN.glb, one whole-timeline clip.
			//
			// Clip naming convention for Bevy / modern engines:
			//   {weapon_type}_{variant:02d}  e.g. "axe_01", "sword_13", "pike_05"
			// ------------------------------------------------------------------
			if (!splitMerged && doMotionSets && !bipStem.empty() && sourceBody)
			{
				const std::vector<std::filesystem::path> motionFiles =
					CollectMotionFiles(inputDir, bipStem);

				if (!motionFiles.empty())
					std::cout << "  [skel] Found " << motionFiles.size() << " weapon motion set(s)\n";

				const std::filesystem::path weaponDir = skelDir / "weapon";
				std::filesystem::create_directories(weaponDir);

				int motionIdx = 1;
				for (const auto& motionSmb : motionFiles)
				{
					const int motionFileFilter = motionIdx <= static_cast<int>(extraMotionFrames.size())
						? extraMotionFrames[static_cast<std::size_t>(motionIdx - 1)]
						: -1;

					// Look for an exact companion INX ({stem}.inx) alongside the SMB.
					// Do NOT fall back to any INX in the directory to avoid picking up
					// the base Bip INX that lives in the same folder.
					const std::filesystem::path companionInx =
						[&]() -> std::filesystem::path
						{
							const std::filesystem::path candidate =
								motionSmb.parent_path() /
								(motionSmb.stem().string() + ".inx");
							return std::filesystem::exists(candidate)
								? candidate
								: std::filesystem::path{};
						}();

					// Detect weapon type from INX content for the output filename.
					const char* weaponType = companionInx.empty()
						? nullptr
						: AssetExporter::DetectWeaponTypeFromInx(companionInx);

					// Build output path:
					//   skeleton/weapon/{type}.glb    weapon type known from INX
					//   skeleton/weapon/motion_NN.glb fallback (no INX / unknown type)
					std::filesystem::path motionGlb;
					std::string motionLabel;
					if (weaponType)
					{
						motionGlb  = weaponDir / (std::string(weaponType) + ".glb");
						motionLabel = std::string("weapon/") + weaponType + ".glb";
					}
					else
					{
						char fallback[32];
						std::snprintf(fallback, sizeof(fallback), "armed_%02d.glb", motionIdx);
						motionGlb  = weaponDir / fallback;
						motionLabel = std::string("weapon/") + fallback;
					}
					++motionIdx;

					// Load the motion SMB. Pass companion INX for clip splitting;
					// BoneLoader falls back to whole-timeline when MotionInxFilePath is empty.
					if (motionFileFilter < 0 && companionInx.empty() && !motionInxPath.empty())
					{
						std::cerr << "  [skel] Skipping "
						          << motionSmb.filename().string()
						          << " (no MotionFrame mapping in " << motionInxPath.filename().string() << ")\n";
						continue;
					}

					AssetExporter::LegacyAssetLoadOptions motionOpts;
					motionOpts.BoneFilePath = motionSmb;
					motionOpts.MotionInxFilePath = !companionInx.empty()
						? companionInx
						: motionInxPath;
					motionOpts.MotionFileFilter = companionInx.empty() ? motionFileFilter : -1;

					std::string motionError;
					AssetExporter::LegacyAssetLoader loader;
					AssetExporter::LoadedScene motionScene;
					if (loader.Load(*sourceBody, motionScene, motionError, motionOpts))
					{
						motionScene.Meshes.clear();
						motionScene.Textures.clear();
						motionScene.Materials.clear();
						for (auto& node : motionScene.Nodes)
							node.MeshIndex = -1;

						AssetExporter::TinyGltfWriter writer;
						if (writer.Write(motionScene, motionGlb, motionError))
						{
							std::cout << "  [skel] " << motionLabel << " <- "
							          << motionSmb.filename().string()
							          << " (" << motionScene.Animations.size() << " clips)\n";
							++exported;
						}
						else
						{
							std::cerr << "  [skel] FAILED " << motionLabel << ": " << motionError << "\n";
							++failed;
						}
					}
					else
					{
						std::cerr << "  [skel] FAILED " << motionLabel << ": " << motionError << "\n";
						++failed;
					}
				}
			}
		}

		// ------------------------------------------------------------------
		// Body / armor export  (mesh + skin, NO animations)
		// ------------------------------------------------------------------
		if (doExportBodies)
		{
			const std::filesystem::path bodyDir = outputDir / "body";
			std::filesystem::create_directories(bodyDir);

			if (bodyFiles.empty() && !hasOnlyBody)
				std::cerr << "  [body] No armor files found for prefix '" << cls.ArmorPrefix << "' in " << inputDir.string() << "\n";

			for (const auto& bodyPath : bodyFiles)
			{
				const std::filesystem::path outGlb = bodyDir / (bodyPath.stem().string() + ".glb");
				std::string assetError;
				// stripAnimations=true: body GLBs are mesh+skin only.
				// At runtime the AnimationPlayer from skeleton/base.glb drives the bones.
				if (ExportAssetToGlb(bodyPath, outGlb, assetError, exportOptions,
				                     /*stripAnimations=*/true))
				{
					std::cout << "  [body] " << bodyPath.filename().string() << " -> " << outGlb.filename().string() << "\n";
					++exported;
				}
				else
				{
					std::cerr << "  [body] FAILED " << bodyPath.filename().string() << ": " << assetError << "\n";
					++failed;
				}
			}
		}

		// ------------------------------------------------------------------
		// Head / face export  (mesh + skin, NO animations)
		// ------------------------------------------------------------------
		if (doExportHeads)
		{
			const std::filesystem::path headDir = outputDir / "head";
			std::filesystem::create_directories(headDir);

			std::vector<std::filesystem::path> headFiles;
			if (hasOnlyHead)
			{
				headFiles.push_back(inputDir / onlyHead);
			}
			else
			{
				headFiles = CollectHeadFiles(inputDir, cls.HeadPrefix);
				if (headFiles.empty())
					std::cerr << "  [head] No head files found for prefix '" << cls.HeadPrefix << "' in " << inputDir.string() << "\n";
			}

			for (const auto& headPath : headFiles)
			{
				const std::filesystem::path outGlb = headDir / (headPath.stem().string() + ".glb");
				std::string assetError;
				if (ExportAssetToGlb(headPath, outGlb, assetError, exportOptions,
				                     /*stripAnimations=*/true))
				{
					std::cout << "  [head] " << headPath.filename().string() << " -> " << outGlb.filename().string() << "\n";
					++exported;
				}
				else
				{
					std::cerr << "  [head] FAILED " << headPath.filename().string() << ": " << assetError << "\n";
					++failed;
				}
			}
		}

		std::cout << "Done: " << exported << " exported, " << failed << " failed.\n";
		return failed > 0 ? 3 : 0;
	}

	// sinGetItemInfo resolves the DropItem identifier, not the inventory icon.
	std::filesystem::path FindItem(const std::filesystem::path& directory, const std::string& value, bool left = false)
	{
		std::filesystem::path path(value);
		if (path.has_parent_path()) return path;
		if (path.has_extension() && std::filesystem::is_regular_file(path)) return path;
		if (!path.has_extension())
		{
			const auto code = StrToLower(value);
			if (code.rfind("it", 0) != 0 && code.rfind("lit", 0) != 0)
				path = (left && code.rfind("wv", 0) == 0 ? "Lit" : "it") + value;
			path.replace_extension(".smd");
		}
		return directory / path;
	}

	int RunItemExport(int argc, char** argv, AssetExporter::LegacyAssetLoadOptions options)
	{
		std::string source, destination, prefix;
		if (!ReadArgument(argc, argv, "--input-path", source) || !std::filesystem::is_directory(source) ||
			!ReadArgument(argc, argv, "--output-path", destination) || destination.empty() ||
			(HasFlag(argc, argv, "--prefix") && !ReadArgument(argc, argv, "--prefix", prefix)))
		{
			std::cerr << "Use --items --input-path <DropItem> --output-path <folder> [--prefix itWA]\n";
			return 1;
		}
		prefix = StrToLower(prefix);
		std::vector<std::filesystem::path> files;
		for (const auto& entry : std::filesystem::directory_iterator(source))
			if (entry.is_regular_file() && StrToLower(entry.path().extension().string()) == ".smd" &&
				StrToLower(entry.path().stem().string()).rfind(prefix, 0) == 0)
				files.push_back(entry.path());
		if (files.empty())
		{
			std::cerr << "No matching SMD items in " << source << "\n";
			return 2;
		}
		std::sort(files.begin(), files.end());
		std::filesystem::create_directories(destination);
		options.ItemLocalSpace = true;
		options.IncludeHiddenFaces = HasFlag(argc, argv, "--include-hidden");
		options.FlipWinding = HasFlag(argc, argv, "--flip-winding");
		int failed = 0;
		for (const auto& path : files)
		{
			auto output = std::filesystem::path(destination) / path.filename();
			output.replace_extension(".glb");
			std::string error;
			if (!ExportAssetToGlb(path, output, error, options))
			{
				std::cerr << "[item] FAILED " << path.filename().string() << ": " << error << "\n";
				++failed;
			}
		}
		std::cout << "Items: " << files.size() - failed << " exported, " << failed << " failed.\n";
		return failed ? 3 : 0;
	}

	// Preserve request order so viewers that play the first clip start with the chosen pose.
	bool SelectClips(AssetExporter::LoadedScene& scene, const std::string& list)
	{
		std::vector<AssetExporter::LoadedAnimation> selected;
		std::set<int> seen;
		const char* cursor = list.data();
		const char* end = cursor + list.size();
		for (;;)
		{
			int index = -1;
			const auto parsed = std::from_chars(cursor, end, index);
			if (parsed.ec != std::errc{} || index < 0 || !seen.insert(index).second) return false;
			auto clip = std::find_if(scene.Animations.begin(), scene.Animations.end(),
				[&](const auto& animation) { return animation.InxEntry == index; });
			if (clip == scene.Animations.end()) return false;
			selected.push_back(std::move(*clip));
			if (parsed.ptr == end) break;
			if (*parsed.ptr != ',') return false;
			cursor = parsed.ptr + 1;
		}
		scene.Animations = std::move(selected);
		return true;
	}

	// Map objects already use map coordinates. Keep them as separate roots
	// because the stage mesh itself carries a Z-up to Y-up conversion.
	bool AppendStageObjects(AssetExporter::LoadedScene& scene, const std::filesystem::path& folder,
		const std::filesystem::path& list, AssetExporter::LegacyAssetLoadOptions options)
	{
		std::ifstream input(list);
		options.StageObject = true;
		options.CollisionOutput = nullptr;
		AssetExporter::LegacyAssetLoader loader;
		std::string file, error;
		int count = 0;
		while (std::getline(input, file))
		{
			if (file.empty() || file.front() == '#') continue;
			const auto path = folder / file;
			AssetExporter::LoadedScene part;
			if (StrToLower(path.extension().string()) != ".smd" || !loader.Load(path, part, error, options))
			{
				std::cerr << "Stage object failed: " << path.string() << " " << error << "\n";
				return false;
			}
			const int nodes = static_cast<int>(scene.Nodes.size());
			const int meshes = static_cast<int>(scene.Meshes.size());
			const int materials = static_cast<int>(scene.Materials.size());
			const int textures = static_cast<int>(scene.Textures.size());
			for (auto& texture : part.Textures)
			{
				texture.Name = "prop_" + std::to_string(count) + "_" + texture.Name;
				scene.Textures.push_back(std::move(texture));
			}
			for (auto& material : part.Materials)
			{
				if (material.BaseColorTextureIndex >= 0) material.BaseColorTextureIndex += textures;
				if (material.LightmapTextureIndex >= 0) material.LightmapTextureIndex += textures;
				scene.Materials.push_back(std::move(material));
			}
			for (auto& mesh : part.Meshes)
			{
				for (auto& p : mesh.Primitives)
					if (p.MaterialIndex >= 0) p.MaterialIndex += materials;
				scene.Meshes.push_back(std::move(mesh));
			}
			for (auto& node : part.Nodes)
			{
				if (node.ParentIndex >= 0) node.ParentIndex += nodes;
				if (node.MeshIndex >= 0) node.MeshIndex += meshes;
				scene.Nodes.push_back(std::move(node));
			}
			for (auto& animation : part.Animations)
			{
				for (auto& channel : animation.Channels) channel.NodeIndex += nodes;
				scene.Animations.push_back(std::move(animation));
			}
			++count;
		}
		if (!input.eof() || !count)
		{
			std::cerr << "Unreadable or empty stage object list: " << list.string() << "\n";
			return false;
		}
		return true;
	}

	void PrintUsage()
	{
		std::cout << "AssetExporter offline\n\n";
		std::cout << "  AssetExporter --stage-object --input <animated.smd> --output <prop.glb>\n";
		std::cout << "  AssetExporter --input <map.smd> --stage-objects <list.txt> --output <map.glb>\n";
		std::cout << "Models: --normals legacy (default) | flat | smooth [--smooth-angle 0..180] (default 100 degrees)\n";
		std::cout << "Model flags (single or player): --all-lods --include-hidden\n";
		std::cout << "Single asset:\n";
		std::cout << "  AssetExporter --input <asset> --output <asset.glb>\n";
		std::cout << "  AssetExporter --input <model.smd> --output <out.glb> --bones <skeleton.smb>\n";
		std::cout << "  AssetExporter --input <model.inx> --output <out.glb>\n";
		std::cout << "  AssetExporter --input <body.smd>  --output <out.glb> --sub-model <head.smd>\n";
		std::cout << "  AssetExporter --input <stage.smd> --output <stage.glb> --collision-output <col.glb> [--collision-walls-only]\n";
		std::cout << "  [flags] --flip-winding --omit-normals --force-opaque --ignore-texlink\n";
		std::cout << "          --no-textures --no-animation --no-skin --diagnostic-checker-texture\n";
		std::cout << "          --diagnostic-solid-texture --diagnostic-double-sided\n";
		std::cout << "          --only-material-index <n> --motion-ini <model.inx>\n\n";
		std::cout << "Items and equipped character (single GLB):\n";
		std::cout << "  AssetExporter --items --input-path <DropItem> --output-path <dir> [--prefix itWA]\n";
		std::cout << "  AssetExporter --item <item.smd> --output <item.glb>\n";
		std::cout << "  AssetExporter --input <body.inx> --head <head.inx> --weapon WA114 --shield DS101 --output <hero.glb>\n";
		std::cout << "  [--item-dir <DropItem>] [--offhand <id|file.smd> instead of --shield]\n";
		std::cout << "  [--weapon-bone <joint>] [--offhand-bone <joint>] [--clips 38,17,27,50,52]\n\n";
		std::cout << "Player batch export (modular character pipeline):\n";
		std::cout << "  AssetExporter --player --input-path <char\\tmABCD> --class <1-11> --output-path <outdir>\n";
		std::cout << "  [optional]  --only-body <file.inx>    export only this armor (skips heads)\n";
		std::cout << "              --only-head <file.inf>    export only this head  (skips bodies)\n";
		std::cout << "              --bones <file.smb>        override auto-detected bone SMB\n";
		std::cout << "              --no-skeleton             skip skeleton export\n";
		std::cout << "              --no-motion-sets          skip weapon stance exports\n";
		std::cout << "  Classes: 1=Fighter 2=Mechanician 3=Pikeman 4=Archer 5=Assassin 6=Martial\n";
		std::cout << "           7=Knight  8=Atalanta    9=Priestess 10=Magician 11=Shaman\n\n";
		std::cout << "Output structure (player):\n";
		std::cout << "  outdir/skeleton/base.glb               skeleton + base animations (no mesh)\n";
		std::cout << "  outdir/skeleton/weapon/armed_NN.glb    weapon motion set N (whole-timeline)\n";
		std::cout << "  outdir/skeleton/weapon/axe.glb         axe   stance clips: axe_01  axe_13  ...\n";
		std::cout << "  outdir/skeleton/weapon/motion_NN.glb   fallback when no companion INX found\n";
		std::cout << "  outdir/body/B001.glb                   armor mesh + skin (no animations)\n";
		std::cout << "  outdir/head/tmh-b01.glb                head  mesh + skin (no animations)\n\n";
		std::cout << "  Base clip names: stand walk run falldown attack damage dead skill sometime\n";
		std::cout << "                   eat fallstand falldamage restart warp yahoo hammer\n";
		std::cout << "                   talk_ar talk_e talk_oh talk_eye talk_blank talk_smile\n";
		std::cout << "                   talk_grumble talk_sorrow talk_startled talk_nature talk_special\n";
		std::cout << "  Weapon clip names: {type}_{variant:02d}  e.g. sword_01  axe_13  pike_05\n";
		std::cout << "  Weapon types:      axe claw hammer mace pike sword sword2 twin gun dual\n\n";
		std::cout << "  Runtime (Bevy): load skeleton/base.glb for AnimationPlayer;\n";
		std::cout << "                  swap weapon/ GLBs on equip; attach body/head mesh GLBs.\n\n";
		std::cout << "Misc:\n";
		std::cout << "  AssetExporter --write-empty-scene <bootstrap.glb>\n";
		std::cout << "  AssetExporter --write-wall-cube   <wall-cube.glb>\n";
	}
}

int main(int argc, char** argv)
{
	try
	{
		if (argc <= 1)
		{
			PrintUsage();
			return 1;
		}

		AssetExporter::LegacyAssetLoadOptions loadOptions;
		std::string mode, angle;
		if (HasFlag(argc, argv, "--normals"))
		{
			ReadArgument(argc, argv, "--normals", mode);
			if (mode == "flat") loadOptions.Normals = AssetExporter::NormalMode::Flat;
			else if (mode == "smooth" || mode == "modern") loadOptions.Normals = AssetExporter::NormalMode::Smooth;
			else if (mode != "legacy")
			{
				std::cerr << "Use --normals legacy, flat or smooth.\n";
				return 1;
			}
		}
		if (HasFlag(argc, argv, "--smooth-angle"))
		{
			ReadArgument(argc, argv, "--smooth-angle", angle);
			auto& value = loadOptions.SmoothAngle;
			const auto end = angle.data() + angle.size();
			const auto parsed = std::from_chars(angle.data(), end, value);
			if (loadOptions.Normals != AssetExporter::NormalMode::Smooth || parsed.ec != std::errc{} ||
				parsed.ptr != end || !std::isfinite(value) || value < 0 || value > 180)
			{
				std::cerr << "Use --normals smooth --smooth-angle <0..180>.\n";
				return 1;
			}
		}
		if (!mode.empty() && HasFlag(argc, argv, "--omit-normals"))
		{
			std::cerr << "Cannot combine --omit-normals and --normals.\n";
			return 1;
		}
		const bool item = HasFlag(argc, argv, "--item");
		const bool batch = HasFlag(argc, argv, "--items");
		const bool player = HasFlag(argc, argv, "--player");
		const bool weapon = HasFlag(argc, argv, "--weapon");
		const bool shield = HasFlag(argc, argv, "--shield");
		const bool offhand = HasFlag(argc, argv, "--offhand");
		const bool equipped = weapon || shield || offhand || HasFlag(argc, argv, "--head");
		const bool clips = HasFlag(argc, argv, "--clips");
		loadOptions.StageObject = HasFlag(argc, argv, "--stage-object");
		std::string stageList;
		if (HasFlag(argc, argv, "--stage-objects") && (loadOptions.StageObject || !HasFlag(argc, argv, "--input") ||
			!ReadArgument(argc, argv, "--stage-objects", stageList) || stageList.empty() || stageList.rfind("--", 0) == 0))
		{
			std::cerr << "Expected --input <map.smd> --stage-objects <list.txt>.\n";
			return 1;
		}
		if (loadOptions.StageObject && (!HasFlag(argc, argv, "--input") || equipped || clips ||
			HasFlag(argc, argv, "--bones") || HasFlag(argc, argv, "--collision-output") ||
			HasFlag(argc, argv, "--sub-model") || HasFlag(argc, argv, "--motion-ini")))
		{
			std::cerr << "Use --stage-object with a rigid SMD and --output.\n";
			return 1;
		}
		for (const char* flag : { "--item", "--weapon", "--shield", "--head", "--offhand",
			"--weapon-bone", "--offhand-bone", "--item-dir", "--clips" })
		{
			std::string value;
			if (HasFlag(argc, argv, flag) && (!ReadArgument(argc, argv, flag, value) ||
				value.empty() || value.rfind("--", 0) == 0))
			{
				std::cerr << "Missing value for " << flag << "\n";
				return 1;
			}
		}
		if ((item + batch + player + HasFlag(argc, argv, "--input") > 1) ||
			((equipped || clips) && (item || batch || player)) ||
			(shield && offhand) || (equipped && HasFlag(argc, argv, "--no-skin")) ||
			(clips && HasFlag(argc, argv, "--no-animation")) ||
			(HasFlag(argc, argv, "--head") && HasFlag(argc, argv, "--sub-model")) ||
			(HasFlag(argc, argv, "--weapon-bone") && !weapon) ||
			(HasFlag(argc, argv, "--offhand-bone") && !shield && !offhand))
		{
			std::cerr << "Incompatible options. Use --input <body.inx> for an equipped character; choose --shield or --offhand.\n";
			return 1;
		}
		if (batch) return RunItemExport(argc, argv, loadOptions);
		// Player batch export mode.
		if (HasFlag(argc, argv, "--player"))
			return RunPlayerExport(argc, argv, loadOptions);

		// Misc output-only modes.
		std::string outputOnlyValue;
		if (ReadArgument(argc, argv, "--write-empty-scene", outputOnlyValue))
		{
			AssetExporter::LoadedScene scene = AssetExporter::CreateBootstrapScene();
			AssetExporter::TinyGltfWriter writer;
			std::string error;
			if (!writer.Write(scene, std::filesystem::path(outputOnlyValue), error))
			{
				std::cerr << "Export failed: " << error << "\n";
				return 3;
			}
			std::cout << "Bootstrap GLB written to " << outputOnlyValue << "\n";
			return 0;
		}

		if (ReadArgument(argc, argv, "--write-wall-cube", outputOnlyValue))
		{
			AssetExporter::LoadedScene scene = CreateWallCubeScene();
			AssetExporter::TinyGltfWriter writer;
			std::string error;
			if (!writer.Write(scene, std::filesystem::path(outputOnlyValue), error))
			{
				std::cerr << "Export failed: " << error << "\n";
				return 3;
			}
			std::cout << "Wall cube GLB written to " << outputOnlyValue << "\n";
			return 0;
		}

		// Single-asset export mode.
		std::string inputValue;
		std::string outputValue;
		if (!ReadArgument(argc, argv, item ? "--item" : "--input", inputValue) || !ReadArgument(argc, argv, "--output", outputValue))
		{
			PrintUsage();
			return 1;
		}

		std::string itemDir;
		if (!ReadArgument(argc, argv, "--item-dir", itemDir) && !item && (weapon || shield || offhand))
			itemDir = (AssetExporter::FindClientRoot(std::filesystem::absolute(inputValue)) / "image/Sinimage/Items/DropItem").string();
		const std::filesystem::path inputPath = item ? FindItem(itemDir, inputValue) : std::filesystem::path(inputValue);
		if (item && StrToLower(inputPath.extension().string()) != ".smd")
		{
			std::cerr << "Expected an item SMD file.\n";
			return 1;
		}
		const std::filesystem::path outputPath = outputValue;

		AssetExporter::LegacyAssetLoader loader;
		loadOptions.ItemLocalSpace = item;
		loadOptions.IncludeAllLods = HasFlag(argc, argv, "--all-lods");
		loadOptions.IncludeHiddenFaces = HasFlag(argc, argv, "--include-hidden");
		loadOptions.FlipWinding                  = HasFlag(argc, argv, "--flip-winding");
		loadOptions.IgnoreTexLink                = HasFlag(argc, argv, "--ignore-texlink");
		loadOptions.UseDiagnosticCheckerTexture  = HasFlag(argc, argv, "--diagnostic-checker-texture");
		loadOptions.UseDiagnosticSolidTexture    = HasFlag(argc, argv, "--diagnostic-solid-texture");
		loadOptions.OnlyMaterialIndex            = ReadIntArgument(argc, argv, "--only-material-index", -1);

		std::string bonesValue;
		if (ReadArgument(argc, argv, "--bones", bonesValue) && !bonesValue.empty())
			loadOptions.BoneFilePath = bonesValue;

		std::string motionIniValue;
		if (ReadArgument(argc, argv, "--motion-ini", motionIniValue) && !motionIniValue.empty())
			loadOptions.MotionInxFilePath = motionIniValue;

		std::string subModelValue;
		if (ReadArgument(argc, argv, "--head", subModelValue))
		{
			loadOptions.SubModelPath = subModelValue;
			if (!loadOptions.SubModelPath.has_parent_path())
				loadOptions.SubModelPath = inputPath.parent_path() / subModelValue;
		}
		if (ReadArgument(argc, argv, "--sub-model", subModelValue) && !subModelValue.empty())
			loadOptions.SubModelPath = subModelValue;

		std::string collisionOutputValue;
		AssetExporter::LoadedScene collisionScene;
		loadOptions.CollisionWallsOnly = HasFlag(argc, argv, "--collision-walls-only");
		if (ReadArgument(argc, argv, "--collision-output", collisionOutputValue) && !collisionOutputValue.empty())
			loadOptions.CollisionOutput = &collisionScene;

		AssetExporter::LoadedScene scene;
		std::string error;

		if (!loader.Load(inputPath, scene, error, loadOptions))
		{
			std::cerr << "Load failed: " << error << "\n";
			return 2;
		}

		if (!stageList.empty())
		{
			std::ifstream stage(inputPath, std::ios::binary);
			AssetExporter::LegacyDataFileHeader header{};
			if (!stage.read(reinterpret_cast<char*>(&header), sizeof(header)) ||
				std::string(header.Header, sizeof(AssetExporter::kStageHeader)-1) != AssetExporter::kStageHeader)
			{
				std::cerr << "--stage-objects requires a stage SMD.\n";
				return 2;
			}
			if (!AppendStageObjects(scene, inputPath.parent_path(), stageList, loadOptions)) return 2;
		}
		if (equipped && scene.SkinJointNodeIndices.empty())
		{
			std::cerr << "Equipment requires a character with a skeleton. Use a player INX or --bones.\n";
			return 2;
		}
		auto attach = [&](const char* flag, const char* slot, bool left) {
			std::string value, socket;
			ReadArgument(argc, argv, flag, value);
			const auto path = FindItem(itemDir, value, left);
			if (StrToLower(path.extension().string()) != ".smd" || !std::filesystem::is_regular_file(path))
			{
				std::cerr << "Item SMD not found: " << path.string() << "\n";
				return false;
			}
			if (!ReadArgument(argc, argv, left ? "--offhand-bone" : "--weapon-bone", socket))
			{
				const auto stem = StrToLower(path.stem().string());
				if (stem.rfind("itwv", 0) == 0 || stem.rfind("litwv", 0) == 0)
					socket = left ? "Bip01 L Forearm" : "Bip01 R Forearm";
				else if (!left) socket = "Bip weapon01";
				else if (shield || stem.rfind("itds", 0) == 0) socket = "Bip01 L Forearm";
				else if (stem.rfind("itwd", 0) == 0) socket = "Bip weapon05";
				else socket = "Bip01 L Hand";
			}
			if (loader.AttachItem(path, socket, slot, scene, error, loadOptions)) return true;
			std::cerr << "Equip failed: " << error << "\n";
			return false;
		};
		if (weapon && !attach("--weapon", "weapon", false)) return 2;
		if (shield && !attach("--shield", "shield", true)) return 2;
		if (offhand && !attach("--offhand", "offhand", true)) return 2;

		std::string entries;
		if (ReadArgument(argc, argv, "--clips", entries) && !SelectClips(scene, entries))
		{
			std::cerr << "Invalid, duplicate or unavailable INX entries: " << entries << "\n";
			return 2;
		}
		if (HasFlag(argc, argv, "--no-animation"))
			scene.Animations.clear();

		if (HasFlag(argc, argv, "--no-skin"))
		{
			scene.SkinJointNodeIndices.clear();
			scene.InverseBindMatrices.clear();
			for (auto& node : scene.Nodes)
				node.SkinIndex = -1;
			for (auto& mesh : scene.Meshes)
				for (auto& prim : mesh.Primitives)
				{
					prim.Joints0.clear();
					prim.Weights0.clear();
				}
		}

		const bool embedTextures         = !HasFlag(argc, argv, "--no-textures");
		const bool diagnosticDoubleSided = HasFlag(argc, argv, "--diagnostic-double-sided");
		const bool omitNormals           = HasFlag(argc, argv, "--omit-normals");
		const bool forceOpaque           = HasFlag(argc, argv, "--force-opaque");

		AssetExporter::TinyGltfWriter writer;
		if (!writer.Write(scene, outputPath, error, embedTextures, diagnosticDoubleSided, omitNormals, forceOpaque))
		{
			std::cerr << "Export failed: " << error << "\n";
			return 3;
		}

		std::cout << "Exported " << scene.Meshes.size() << " mesh(es), "
		          << scene.Nodes.size() << " node(s), "
		          << scene.Materials.size() << " material(s) and "
		          << scene.Textures.size() << " texture(s)";
		if (!scene.SkinJointNodeIndices.empty())
			std::cout << ", " << scene.SkinJointNodeIndices.size() << " joint(s)";
		if (!scene.Animations.empty())
			std::cout << ", " << scene.Animations.size() << " animation(s)";
		std::cout << " to " << outputPath.string() << "\n";

		if (loadOptions.CollisionOutput != nullptr && !collisionScene.Meshes.empty())
		{
			const std::filesystem::path collisionPath = collisionOutputValue;
			if (!writer.Write(collisionScene, collisionPath, error, /*embedTextures=*/false))
			{
				std::cerr << "Collision export failed: " << error << "\n";
				return 3;
			}
			const std::size_t triangleCount = collisionScene.Meshes[0].Primitives[0].Indices.size() / 3;
			std::cout << "Collision exported " << triangleCount << " triangle(s) to " << collisionPath.string() << "\n";
		}

		return 0;
	}
	catch (const std::exception& exception)
	{
		std::cerr << "Unhandled exception: " << exception.what() << "\n";
		return 10;
	}
	catch (...)
	{
		std::cerr << "Unhandled non-standard exception.\n";
		return 11;
	}
}
