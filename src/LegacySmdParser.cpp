#include "LegacySmdParser.h"

#include "Pch.h"
#include "smLib3d/smd3d.h"

#include <limits>
#include <iostream>
#include <string>
#include <unordered_map>
#include <vector>

extern smVERTEX smWorldVertex[RENDER_VERTEX_MAX];

namespace AssetExporter
{
	namespace
	{
		constexpr float FixedPointScale = 1.0f / 256.0f;

		std::string SafeLegacyString(const char* value, std::size_t maxLength)
		{
			if (!value || maxLength == 0)
				return {};

			std::size_t length = 0;
			while (length < maxLength && value[length] != '\0')
				++length;

			return std::string(value, length);
		}

		int FindOrAddTexture(ExportScene& scene, const std::string& texturePath)
		{
			if (texturePath.empty())
				return -1;

			for (int i = 0; i < static_cast<int>(scene.Textures.size()); ++i)
			{
				if (_stricmp(scene.Textures[i].SourcePath.c_str(), texturePath.c_str()) == 0)
					return i;
			}

			ExportTexture texture;
			texture.Name = std::filesystem::path(texturePath).stem().string();
			texture.SourcePath = texturePath;
			scene.Textures.push_back(std::move(texture));
			return static_cast<int>(scene.Textures.size() - 1);
		}

		int FindOrAddStageMaterial(ExportScene& scene, smMATERIAL* material)
		{
			if (!material)
				return -1;

			const std::string materialName = (material->TextureCounter > 0 && material->smTexture[0])
				? SafeLegacyString(material->smTexture[0]->Name, 64)
				: std::string("material_") + std::to_string(scene.Materials.size());

			for (int i = 0; i < static_cast<int>(scene.Materials.size()); ++i)
			{
				if (_stricmp(scene.Materials[i].Name.c_str(), materialName.c_str()) == 0)
					return i;
			}

			ExportMaterial exportMaterial;
			exportMaterial.Name = materialName;
			exportMaterial.AlphaBlend = material->Transparency > 0.0f || material->MapOpacity != 0;
			exportMaterial.DoubleSided = material->TwoSide != 0;

			if (material->TextureCounter > 0 && material->smTexture[0])
			{
				const std::string texturePath = SafeLegacyString(material->smTexture[0]->Name, 64);
				exportMaterial.BaseColorTextureIndex = FindOrAddTexture(scene, texturePath);
			}

			scene.Materials.push_back(std::move(exportMaterial));
			return static_cast<int>(scene.Materials.size() - 1);
		}

		void ResetMaterialRuntime()
		{
			g_IsReadTextures = 0;
			smTexture.Init();
			smMaterial = nullptr;
			smMaterialGroup = nullptr;
		}

		Float3 ConvertObjectPosition(const smVERTEX& vertex)
		{
			return {
				static_cast<float>(vertex.x) * FixedPointScale,
				static_cast<float>(vertex.z) * FixedPointScale,
				static_cast<float>(vertex.y) * FixedPointScale
			};
		}

		Float3 ConvertObjectNormal(const smVERTEX& vertex)
		{
			const float x = static_cast<float>(vertex.nx);
			const float y = static_cast<float>(vertex.nz);
			const float z = static_cast<float>(vertex.ny);
			const float length = std::sqrt(x * x + y * y + z * z);

			if (length <= std::numeric_limits<float>::epsilon())
				return {0.0f, 1.0f, 0.0f};

			return {x / length, y / length, z / length};
		}

		Float3 ConvertStagePosition(const smSTAGE_VERTEX& vertex)
		{
			return {
				static_cast<float>(vertex.x) * FixedPointScale,
				static_cast<float>(vertex.y) * FixedPointScale,
				static_cast<float>(vertex.z) * FixedPointScale
			};
		}

		Float3 ConvertStageNormal(const smSTAGE_FACE& face)
		{
			const float x = static_cast<float>(face.VectNormal[0]);
			const float y = static_cast<float>(face.VectNormal[1]);
			const float z = static_cast<float>(face.VectNormal[2]);
			const float length = std::sqrt(x * x + y * y + z * z);

			if (length <= std::numeric_limits<float>::epsilon())
				return {0.0f, 1.0f, 0.0f};

			return {x / length, y / length, z / length};
		}

		void AppendObjectFaces(smOBJ3D* object, ExportPrimitive& primitive)
		{
			const int corners[3] = {0, 2, 1};
			for (int faceIndex = 0; faceIndex < object->nFace; ++faceIndex)
			{
				smFACE& face = object->Face[faceIndex];

				for (int outputCorner = 0; outputCorner < 3; ++outputCorner)
				{
					const int corner = corners[outputCorner];
					const WORD vertexIndex = face.v[corner];
					if (vertexIndex >= object->nVertex)
						continue;
					const smVERTEX& vertex = object->Vertex[vertexIndex];

					primitive.Positions.push_back(ConvertObjectPosition(vertex));
					primitive.Normals.push_back(ConvertObjectNormal(vertex));
					primitive.TexCoords.push_back({});

					primitive.Indices.push_back(static_cast<std::uint32_t>(primitive.Indices.size()));
				}
			}
		}

		void AppendStageFace(smSTAGE3D& stage, smSTAGE_FACE& face, ExportPrimitive& primitive)
		{
			const int corners[3] = {0, 2, 1};
			smTEXLINK* texLink = face.lpTexLink;
			const Float3 normal = ConvertStageNormal(face);

			for (int outputCorner = 0; outputCorner < 3; ++outputCorner)
			{
				const int corner = corners[outputCorner];
				const WORD vertexIndex = face.Vertex[corner];
				const smSTAGE_VERTEX& vertex = stage.Vertex[vertexIndex];

				primitive.Positions.push_back(ConvertStagePosition(vertex));
				primitive.Normals.push_back(normal);

				if (texLink)
					primitive.TexCoords.push_back({texLink->u[corner], 1.0f - texLink->v[corner]});
				else
					primitive.TexCoords.push_back({});

				primitive.Indices.push_back(static_cast<std::uint32_t>(primitive.Indices.size()));
			}
		}

		void BuildSceneFromPattern(smPAT3D& pattern, ExportScene& scene)
		{
			scene = {};

			for (int objectIndex = 0; objectIndex < pattern.nObj3d; ++objectIndex)
			{
				smOBJ3D* object = pattern.obj3d[objectIndex];
				std::cerr << "[AssetExporter] Object[" << objectIndex << "] name=" << (object ? object->NodeName : "<null>")
				          << " faces=" << (object ? object->nFace : -1)
				          << " vertices=" << (object ? object->nVertex : -1) << "\n";
				if (!object || object->nFace <= 0)
					continue;

				ExportMesh mesh;
				mesh.Name = SafeLegacyString(object->NodeName, 32);
				AppendObjectFaces(object, mesh.Primitive);

				ExportNode node;
				node.Name = SafeLegacyString(object->NodeName, 32);
				node.ParentName = SafeLegacyString(object->NodeParent, 32);
				node.MeshIndex = static_cast<int>(scene.Meshes.size());

				scene.Meshes.push_back(std::move(mesh));
				scene.Nodes.push_back(std::move(node));
			}

			for (int nodeIndex = 0; nodeIndex < static_cast<int>(scene.Nodes.size()); ++nodeIndex)
			{
				for (int parentIndex = 0; parentIndex < static_cast<int>(scene.Nodes.size()); ++parentIndex)
				{
					if (!scene.Nodes[nodeIndex].ParentName.empty() &&
						_stricmp(scene.Nodes[nodeIndex].ParentName.c_str(), scene.Nodes[parentIndex].Name.c_str()) == 0)
					{
						scene.Nodes[nodeIndex].ParentIndex = parentIndex;
						break;
					}
				}
			}
		}

		void BuildSceneFromStage(const std::filesystem::path& inputPath, smSTAGE3D& stage, ExportScene& scene)
		{
			scene = {};
			scene.SourceDirectory = inputPath.parent_path().string();
			std::unordered_map<int, int> materialToMeshIndex;
			const std::string stageName = inputPath.stem().string();

			for (int faceIndex = 0; faceIndex < stage.nFace; ++faceIndex)
			{
				smSTAGE_FACE& face = stage.Face[faceIndex];
				const int legacyMaterialIndex = static_cast<int>(face.Vertex[3]);
				smMATERIAL* material = nullptr;
				if (stage.smMaterial && legacyMaterialIndex >= 0 && legacyMaterialIndex < static_cast<int>(stage.smMaterialGroup ? stage.smMaterialGroup->MaterialCount : 0))
					material = &stage.smMaterial[legacyMaterialIndex];

				int exportMaterialIndex = FindOrAddStageMaterial(scene, material);

				auto foundMesh = materialToMeshIndex.find(legacyMaterialIndex);
				if (foundMesh == materialToMeshIndex.end())
				{
					ExportMesh mesh;
					mesh.Name = stageName + "_" + std::to_string(legacyMaterialIndex);
					mesh.Primitive.MaterialIndex = exportMaterialIndex;

					ExportNode node;
					node.Name = mesh.Name;
					node.MeshIndex = static_cast<int>(scene.Meshes.size());

					scene.Meshes.push_back(std::move(mesh));
					scene.Nodes.push_back(std::move(node));
					foundMesh = materialToMeshIndex.emplace(legacyMaterialIndex, static_cast<int>(scene.Meshes.size() - 1)).first;
				}

				AppendStageFace(stage, face, scene.Meshes[foundMesh->second].Primitive);
			}
		}
	}

	bool LegacySmdParser::ParseModel(const std::filesystem::path& inputPath, ExportScene& scene, std::string& error) const
	{
		scene = {};
		ResetMaterialRuntime();

		std::string path = inputPath.string();
		std::cerr << "[AssetExporter] Loading asset via legacy loaders: " << path << "\n";
		scene.SourceDirectory = inputPath.parent_path().string();

		smSTAGE3D stage;
		if (stage.LoadFile(path.data()))
		{
			std::cerr << "[AssetExporter] Loaded as stage. Faces=" << stage.nFace << " Vertices=" << stage.nVertex << "\n";
			BuildSceneFromStage(inputPath, stage, scene);
			return true;
		}
		std::cerr << "[AssetExporter] Stage loader rejected asset, trying pattern loader.\n";

		smPAT3D* pattern = new smPAT3D();
		if (pattern->LoadFile(path.data()))
		{
			std::cerr << "[AssetExporter] Loaded as pattern. Objects=" << pattern->nObj3d << "\n";
			BuildSceneFromPattern(*pattern, scene);
			std::cerr << "[AssetExporter] Pattern scene built. Meshes=" << scene.Meshes.size() << " Nodes=" << scene.Nodes.size() << "\n";
			return true;
		}
		delete pattern;

		error = "The legacy engine loaders could not load this asset as stage or model.";
		return false;
	}
}
