#include "LegacyAssetLoader.h"

#include "AnimationLoader.h"
#include "BinaryReader.h"
#include "BoneLoader.h"
#include "LegacyFormats.h"
#include "ModelLoader.h"
#include "PathResolver.h"
#include "StageLoader.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <string>

namespace AssetExporter
{
	// Explicit heads can themselves be INX/INF descriptors. Resolve their own
	// model and LOD groups, reusing the body's joint indices and bind pose.
	static bool LoadInto(const std::filesystem::path& inputPath, LoadedScene& scene, std::string& error,
		const LegacyAssetLoadOptions& options, const std::map<std::string, BoneData>* sharedBones = nullptr)
	{
		if (inputPath.empty())
		{
			error = "Input path is empty.";
			return false;
		}

		if (!std::filesystem::exists(inputPath))
		{
			error = "Input asset was not found: " + inputPath.string();
			return false;
		}

		// Resolve INX: read szModelFile and szMotionFile, then dispatch as SMD+SMB.
		std::string inputExtension = inputPath.extension().string();
		std::transform(inputExtension.begin(), inputExtension.end(), inputExtension.begin(),
			[](unsigned char c) { return static_cast<char>(std::tolower(c)); });

		std::vector<std::string> secondaryObjects;
		std::filesystem::path modelPath    = inputPath;
		std::filesystem::path bonePath     = sharedBones ? std::filesystem::path{} : options.BoneFilePath;
		std::filesystem::path motionInx = options.MotionInxFilePath;
		std::filesystem::path subModelPath = options.SubModelPath;

		if (inputExtension == ".inf")
		{
			const auto compiled = PreferHeadInx(inputPath);
			if (compiled != inputPath) return LoadInto(compiled, scene, error, options, sharedBones);
			auto head = ReadHeadInf(inputPath);
			if (head.Model.empty())
			{
				error = "Missing head model reference in INF: " + inputPath.string();
				return false;
			}
			const auto model = std::filesystem::path(head.Model).replace_extension(".smd").string();
			modelPath = ResolveLegacyPath(inputPath, model);
			if (modelPath.empty())
			{
				error = "Model not found for INF " + inputPath.string() + ": " + model;
				return false;
			}
			if (!options.IncludeAllLods) secondaryObjects = std::move(head.Secondary);
			if (bonePath.empty())
			{
				std::filesystem::path linked;
				bonePath = ResolveMotionLink(inputPath, linked);
				if (motionInx.empty()) motionInx = linked;
			}
		}
		else if (inputExtension == ".inx")
		{
			std::ifstream inxFile(inputPath, std::ios::binary);
			if (!inxFile.is_open())
			{
				error = "Failed to open INX file: " + inputPath.string();
				return false;
			}

			// Measure file size to detect full smMODELINFO INX (player/character files).
			inxFile.seekg(0, std::ios::end);
			const auto inxFileSize = static_cast<std::size_t>(inxFile.tellg());
			inxFile.seekg(0, std::ios::beg);

			char szModelFile[65]    = {};
			char szMotionFile[65]   = {};
			char szSubModelFile[65] = {};
			inxFile.read(szModelFile,  64);
			inxFile.read(szMotionFile, 64);

			// Full smMODELINFO INX files (player characters) are 95268 bytes and carry
			// szSubModelFile (head/face model) at offset 128, right after szMotionFile.
			// Smaller INX files are the compact format used by monsters and items.
			constexpr std::size_t kFullModelInfoSize = 95268;
			if (inxFileSize == kFullModelInfoSize)
			{
				inxFile.read(szSubModelFile, 64);
			}

			// Three smMODELINFO groups at 0xC0: count followed by four 16-byte names.
			// Keep shared objects and helpers absent from all groups.
			if (!options.IncludeAllLods && inxFileSize >= 192 + 3 * 68)
			{
				inxFile.seekg(192);
				std::vector<std::string> primary;
				for (int group = 0; group < 3; ++group)
				{
					std::int32_t count = 0;
					char names[4][16] = {};
					if (!inxFile.read(reinterpret_cast<char*>(&count), sizeof(count)) ||
						!inxFile.read(&names[0][0], sizeof(names)) || count < 0 || count > 4)
					{
						secondaryObjects.clear();
						break;
					}
					for (int i = 0; i < count; ++i)
					{
						std::string name(names[i], strnlen(names[i], sizeof(names[i])));
						if (name.empty()) continue;
						if (group == 0)
							primary.push_back(name);
						else if (!primary.empty() && std::none_of(primary.begin(), primary.end(),
							[&](const std::string& other) { return _stricmp(name.c_str(), other.c_str()) == 0; }))
							secondaryObjects.push_back(name);
					}
				}
			}

			std::cout << "[INX] " << inputPath.filename().string()
			          << " (" << inxFileSize << " bytes)\n";
			std::cout << "[INX]   szModelFile:    \"" << szModelFile << "\"\n";
			std::cout << "[INX]   szMotionFile:   \"" << szMotionFile << "\"\n";
			if (inxFileSize == kFullModelInfoSize)
				std::cout << "[INX]   szSubModelFile: \"" << szSubModelFile << "\"\n";

			// Convert ASE paths to SMD/SMB by replacing extension.
			auto ChangeExtension = [](const std::string& rawPath, const std::string& newExt) -> std::string
			{
				const std::filesystem::path p(rawPath);
				return (p.parent_path() / (p.stem().string() + newExt)).string();
			};

			const std::string rawModel    = szModelFile[0]    ? ChangeExtension(szModelFile,    ".smd") : "";
			const std::string rawMotion   = szMotionFile[0]   ? ChangeExtension(szMotionFile,   ".smb") : "";
			const std::string rawSubModel = szSubModelFile[0] ? ChangeExtension(szSubModelFile, ".smd") : "";

			if (rawModel.empty())
			{
				error = "Empty model reference in INX: " + inputPath.string();
				return false;
			}
			modelPath = ResolveLegacyPath(inputPath, rawModel);
			if (modelPath.empty())
			{
				error = "Model not found for INX " + inputPath.string() + ": " + rawModel;
				return false;
			}
			std::cout << "[INX]   model -> " << modelPath.string() << "\n";

			if (!rawMotion.empty() && bonePath.empty())
			{
				const std::filesystem::path resolved = ResolveLegacyPath(inputPath, rawMotion);
				if (!resolved.empty())
				{
					bonePath = resolved;
					// M1Bip.inx references m1.smb. Its own clips take precedence
					// over any unrelated INX files sharing the bone directory.
					if (motionInx.empty() && !ReadAnimClipsFromInx(inputPath).empty())
						motionInx = inputPath;
				}
				std::cout << "[INX]   motion -> "
				          << (resolved.empty() ? "NOT FOUND (" + rawMotion + ")" : resolved.string()) << "\n";
			}
			else if (!rawMotion.empty())
			{
				std::cout << "[INX]   motion -> overridden by --bones option\n";
			}
			else
			{
				if (bonePath.empty())
				{
					std::filesystem::path linked;
					bonePath = ResolveMotionLink(inputPath, linked);
					if (motionInx.empty()) motionInx = linked;
				}
				std::cout << "[INX]   motion -> "
				          << (bonePath.empty() ? "(empty, no bone file)" : bonePath.string()) << "\n";
			}

			if (!rawSubModel.empty() && subModelPath.empty())
			{
				const std::filesystem::path resolved = ResolveLegacyPath(inputPath, rawSubModel);
				if (!resolved.empty())
					subModelPath = resolved;
				std::cout << "[INX]   submodel -> "
				          << (resolved.empty() ? "NOT FOUND (" + rawSubModel + ")" : resolved.string()) << "\n";
			}
		}

		if (!std::filesystem::exists(modelPath))
		{
			error = "Model file not found: " + modelPath.string();
			return false;
		}

		BinaryReader reader(modelPath);
		if (!reader.IsOpen())
		{
			error = "Failed to open legacy asset.";
			return false;
		}

		LegacyDataFileHeader fileHeader = {};
		if (!reader.Read(fileHeader))
		{
			error = "Failed to read legacy asset header.";
			return false;
		}

		if (options.StageObject)
		{
			std::map<std::string, BoneData> nodes;
			if (!LoadBoneFile(modelPath, scene, nodes, error, {}, -1, -1, true)) return false;
			if (scene.Nodes.size() != static_cast<std::size_t>(fileHeader.ObjCounter) ||
				nodes.size() != scene.Nodes.size())
			{
				error = "Stage object requires unique node names.";
				return false;
			}
			scene.SkinJointNodeIndices.clear();
			scene.InverseBindMatrices.clear();
			return LoadModel(modelPath, fileHeader, reader, scene, error, options, {});
		}
		if (sharedBones || options.ItemLocalSpace)
		{
			if (std::strncmp(fileHeader.Header, kModelHeader, sizeof(kModelHeader) - 1) != 0)
			{
				error = "Expected an SMD model: " + modelPath.string();
				return false;
			}
			if (sharedBones)
			{
				if (!bonePath.empty() && !options.BoneFilePath.empty() &&
					!std::filesystem::equivalent(bonePath, options.BoneFilePath))
				{
					error = "Head and body reference different skeletons.";
					return false;
				}
				return LoadModel(modelPath, fileHeader, reader, scene, error, options, *sharedBones, secondaryObjects);
			}
			return LoadModel(modelPath, fileHeader, reader, scene, error, options, {}, secondaryObjects);
		}

		// Load bone file first so boneMap is available for LoadModel.
		std::map<std::string, BoneData> boneMap;
		if (!bonePath.empty() && std::filesystem::exists(bonePath))
		{
			std::string boneError;
			if (!LoadBoneFile(
				bonePath,
				scene,
				boneMap,
				boneError,
				motionInx,
				options.MotionFileFilter,
				options.MotionFileFilterMax))
			{
				std::cout << "[BONE] Failed to load bone file: " << boneError << "\n";
				// Non-fatal: continue without skin/animation.
				boneMap.clear();
				scene.SkinJointNodeIndices.clear();
				scene.InverseBindMatrices.clear();
				scene.Animations.clear();
				scene.Nodes.clear();
			}
			else
			{
				std::cout << "[BONE] Loaded " << boneMap.size() << " bones from "
				          << bonePath.filename().string() << "\n";
			}
		}
		else if (!bonePath.empty())
		{
			std::cout << "[BONE] Bone file not found: " << bonePath.string() << "\n";
		}

		if (std::strncmp(fileHeader.Header, kModelHeader, sizeof(kModelHeader) - 1) == 0)
		{
			if (!LoadModel(modelPath, fileHeader, reader, scene, error, options, boneMap, secondaryObjects))
				return false;

			if (!options.SubModelPath.empty())
			{
				const auto savedName = scene.Name;
				auto headOptions = options;
				headOptions.SubModelPath.clear();
				headOptions.BoneFilePath = bonePath;
				const bool ok = LoadInto(subModelPath, scene, error, headOptions, &boneMap);
				scene.Name = savedName;
				return ok;
			}

			// Player characters have a sub-model (head/face mesh) stored in szSubModelFile.
			// Load it into the same scene so body and head share the skeleton and animations.
			if (!subModelPath.empty() && std::filesystem::exists(subModelPath))
			{
				BinaryReader subReader(subModelPath);
				if (subReader.IsOpen())
				{
					LegacyDataFileHeader subHeader = {};
					if (subReader.Read(subHeader) &&
					    std::strncmp(subHeader.Header, kModelHeader, sizeof(kModelHeader) - 1) == 0)
					{
						// Preserve the body scene name; LoadModel overwrites it with the sub-model stem.
						const std::string savedName = scene.Name;
						std::string subError;
						// Non-fatal: missing or corrupt head model does not invalidate the body.
						LoadModel(subModelPath, subHeader, subReader, scene, subError, options, boneMap);
						scene.Name = savedName;
					}
				}
			}

			return true;
		}

		if (std::strncmp(fileHeader.Header, kStageHeader, sizeof(kStageHeader) - 1) != 0)
		{
			error = "Unsupported file format. Expected `SMD Stage data Ver 0.72` or `SMD Model data Ver 0.62`.";
			return false;
		}

		return LoadStage(inputPath, modelPath, fileHeader, reader, scene, error, options);
	}

	bool LegacyAssetLoader::Load(const std::filesystem::path& inputPath, LoadedScene& scene, std::string& error, const LegacyAssetLoadOptions& options) const
	{
		scene = {};
		return LoadInto(inputPath, scene, error, options);
	}

	bool LegacyAssetLoader::AttachItem(const std::filesystem::path& path, const std::string& socket,
		const std::string& slot, LoadedScene& scene, std::string& error, const LegacyAssetLoadOptions& options) const
	{
		const auto joint = std::find_if(scene.SkinJointNodeIndices.begin(), scene.SkinJointNodeIndices.end(),
			[&](int i) { return _stricmp(scene.Nodes[i].Name.c_str(), socket.c_str()) == 0; });
		if (joint == scene.SkinJointNodeIndices.end())
		{
			error = "Missing joint '" + socket + "' for " + slot + " on " + scene.Name;
			return false;
		}
		const int parent = *joint;
		auto itemOptions = options;
		itemOptions.ItemLocalSpace = true;
		itemOptions.SubModelPath.clear();
		itemOptions.OnlyMaterialIndex = -1;
		const auto savedName = scene.Name;
		if (!LoadInto(path, scene, error, itemOptions)) return false;
		auto& node = scene.Nodes.back();
		node.ParentIndex = parent;
		node.Name = slot + "_" + node.Name;
		scene.Name = savedName;
		std::cout << "[equip] " << node.Name << " -> " << scene.Nodes[parent].Name << "\n";
		return true;
	}
}
