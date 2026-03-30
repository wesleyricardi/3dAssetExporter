#include "StageLoader.h"

#include "MaterialLoader.h"
#include "PathResolver.h"
#include "TextureLoader.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>

namespace AssetExporter
{
	namespace
	{
		LegacyPoint3D ConvertStagePoint(const LegacyStageVertex& vertex)
		{
			LegacyPoint3D result = {};
			result.x = vertex.x;
			result.y = vertex.z;
			result.z = vertex.y;
			return result;
		}

		void AppendVertex(
			LoadedPrimitive& primitive,
			const LegacyStageVertex& a,
			const LegacyStageVertex& b,
			const LegacyStageVertex& c,
			const LegacyTexLink* texLink,
			const bool flipWinding,
			const bool ignoreTexLink)
		{
			const LegacyPoint3D pa = ConvertStagePoint(a);
			const LegacyPoint3D pb = ConvertStagePoint(b);
			const LegacyPoint3D pc = ConvertStagePoint(c);

			const std::array<LegacyPoint3D, 3> positions = { pa, pb, pc };

			const float ax = static_cast<float>(positions[0].x) * kLegacyFixedPointScale;
			const float ay = static_cast<float>(positions[0].y) * kLegacyFixedPointScale;
			const float az = static_cast<float>(positions[0].z) * kLegacyFixedPointScale;
			const float bx = static_cast<float>(positions[1].x) * kLegacyFixedPointScale;
			const float by = static_cast<float>(positions[1].y) * kLegacyFixedPointScale;
			const float bz = static_cast<float>(positions[1].z) * kLegacyFixedPointScale;
			const float cx = static_cast<float>(positions[2].x) * kLegacyFixedPointScale;
			const float cy = static_cast<float>(positions[2].y) * kLegacyFixedPointScale;
			const float cz = static_cast<float>(positions[2].z) * kLegacyFixedPointScale;

			const float abx = bx - ax;
			const float aby = by - ay;
			const float abz = bz - az;
			const float acx = cx - ax;
			const float acy = cy - ay;
			const float acz = cz - az;

			float nx = (aby * acz) - (abz * acy);
			float ny = (abz * acx) - (abx * acz);
			float nz = (abx * acy) - (aby * acx);
			const float length = std::sqrt((nx * nx) + (ny * ny) + (nz * nz));
			if (length > 0.000001f)
			{
				nx /= length;
				ny /= length;
				nz /= length;
			}
			else
			{
				nx = 0.0f;
				ny = 1.0f;
				nz = 0.0f;
			}

			const unsigned int baseIndex = static_cast<unsigned int>(primitive.Positions.size() / 3);
			for (std::size_t index = 0; index < positions.size(); ++index)
			{
				primitive.Positions.push_back(static_cast<float>(positions[index].x) * kLegacyFixedPointScale);
				primitive.Positions.push_back(static_cast<float>(positions[index].y) * kLegacyFixedPointScale);
				primitive.Positions.push_back(static_cast<float>(positions[index].z) * kLegacyFixedPointScale);

				primitive.Normals.push_back(nx);
				primitive.Normals.push_back(ny);
				primitive.Normals.push_back(nz);

				if (!ignoreTexLink && texLink)
				{
					primitive.TexCoords0.push_back(texLink->u[index]);
					primitive.TexCoords0.push_back(texLink->v[index] + 1.0f);
				}
				else
				{
					static constexpr float fallbackUVs[3][2] =
					{
						{ 0.0f, 0.0f },
						{ 1.0f, 0.0f },
						{ 0.0f, 1.0f },
					};
					primitive.TexCoords0.push_back(fallbackUVs[index][0]);
					primitive.TexCoords0.push_back(fallbackUVs[index][1]);
				}
			}

			primitive.Indices.push_back(baseIndex + 0);
			primitive.Indices.push_back(baseIndex + (flipWinding ? 2u : 1u));
			primitive.Indices.push_back(baseIndex + (flipWinding ? 1u : 2u));
		}
	}

	bool LoadStage(
		const std::filesystem::path& inputPath,
		const std::filesystem::path& modelPath,
		const LegacyDataFileHeader& fileHeader,
		BinaryReader& reader,
		LoadedScene& scene,
		std::string& error,
		const LegacyAssetLoadOptions& options)
	{
		LegacyStageHeader stage = {};
		if (!reader.Read(stage))
		{
			error = "Failed to read legacy stage header.";
			return false;
		}

		std::vector<ParsedMaterial> parsedMaterials;
		if (fileHeader.MatCounter > 0 && !LoadMaterialGroup(reader, fileHeader.MatCounter, parsedMaterials, error))
		{
			return false;
		}

		// For stage files the geometry follows sequentially after the stage
		// header and material group. Unlike model SMDs, `FirstObjInfoPoint`
		// is not a trustworthy geometry offset here.

		std::vector<LegacyStageVertex> vertices;
		std::vector<LegacyStageFace> faces;
		std::vector<LegacyTexLink> texLinks;

		if (!reader.ReadVector(vertices, static_cast<std::size_t>(stage.VertexCount)))
		{
			error = "Failed to read stage vertex array.";
			return false;
		}

		if (!reader.ReadVector(faces, static_cast<std::size_t>(stage.FaceCount)))
		{
			error = "Failed to read stage face array.";
			return false;
		}

		if (!reader.ReadVector(texLinks, static_cast<std::size_t>(stage.TexLinkCount)))
		{
			error = "Failed to read stage texlink array.";
			return false;
		}

		if (stage.LightCount > 0 && !reader.Skip(sizeof(LegacyLight3D) * static_cast<std::size_t>(stage.LightCount)))
		{
			error = "Failed to skip legacy light array.";
			return false;
		}

		scene.Name = modelPath.stem().string();

		// Pre-classify every material as visual or collision before exporting either.
		// This is done in a separate pass so isCollisionMaterial is always complete,
		// independent of the OnlyMaterialIndex debug filter applied in the export loop.
		std::vector<bool> isCollisionMaterial(parsedMaterials.size(), false);
		for (std::size_t i = 0; i < parsedMaterials.size(); ++i)
		{
			if (parsedMaterials[i].Header.InUse)
			{
				isCollisionMaterial[i] = IsCollisionWallMaterial(parsedMaterials[i]);
			}
		}

		std::vector<int> exportedMaterialIndex(parsedMaterials.size(), -1);
		for (std::size_t materialIndex = 0; materialIndex < parsedMaterials.size(); ++materialIndex)
		{
			if (options.OnlyMaterialIndex >= 0 && static_cast<int>(materialIndex) != options.OnlyMaterialIndex)
			{
				continue;
			}

			// Collision-only materials are never part of the visual scene.
			// Their geometry is routed to CollisionOutput in the face loop below.
			if (isCollisionMaterial[materialIndex])
			{
				continue;
			}

			const ParsedMaterial& legacyMaterial = parsedMaterials[materialIndex];
			std::string baseExtension;
			if (!legacyMaterial.TextureNames.empty())
			{
				baseExtension = std::filesystem::path(legacyMaterial.TextureNames.front()).extension().string();
				std::transform(baseExtension.begin(), baseExtension.end(), baseExtension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			}

			LoadedMaterial material;
			// AlphaMask (GLTF MASK): set when MapOpacity flag is explicitly set OR when a separate
			// alpha texture file exists (design-time signal that the artist provided a cutout mask).
			//
			// AlphaBlend (GLTF BLEND): only for blend modes that drive blending via the texture alpha
			// channel. Per D3D render states in smrend3d.cpp:
			//   BLEND_ALPHA (1): SrcAlpha/InvSrcAlpha  -- standard alpha transparency; exact GLTF BLEND match.
			//   BLEND_LAMP  (4): SrcAlpha/One  -- additive (glow on top, not see-through). GLTF BLEND
			//     would make lamp geometry transparent instead of glowing. Export OPAQUE; glow lost but
			//     geometry stays solid. Stage lamps/particles that need additive would require a
			//     GLTF extension (KHR_materials_transmission or custom); not supported here.
			//   BLEND_COLOR (2): SrcColor/InvSrcColor  -- RGB modulation, not alpha-driven -> OPAQUE.
			//   BLEND_SHADOW(3): Zero/SrcColor         -- darkens background by RGB -> OPAQUE.
			//   BLEND_ADDCOLOR(5): SrcColor/One        -- additive RGB -> OPAQUE.
			//   BLEND_INVSHADOW(6): Zero/InvSrcColor   -- brightens by RGB inverse -> OPAQUE.
			// Only BLEND_ALPHA (1) maps cleanly to GLTF BLEND: both use SrcAlpha/InvSrcAlpha.
			const bool hasAlphaTexture =
				!legacyMaterial.TextureAlphaNames.empty() &&
				!legacyMaterial.TextureAlphaNames.front().empty();
			const bool stageTextureCanHaveAlpha = (baseExtension == ".tga") || hasAlphaTexture;
			material.AlphaMask = legacyMaterial.Header.MapOpacity != 0 || hasAlphaTexture;
			material.AlphaBlend = !material.AlphaMask && (legacyMaterial.Header.BlendType == 1 /* BLEND_ALPHA */) && stageTextureCanHaveAlpha;
			material.AlphaCutoff = 60.0f / 255.0f;
			material.DoubleSided = legacyMaterial.Header.TwoSide != 0;
			material.Name = "material_" + std::to_string(materialIndex);

			if (!legacyMaterial.TextureNames.empty())
			{
				const std::filesystem::path resolved = ResolveLegacyPath(inputPath, legacyMaterial.TextureNames.front());
				if (!legacyMaterial.TextureNames.front().empty())
				{
					material.Name = std::filesystem::path(legacyMaterial.TextureNames.front()).stem().string();
				}
				if (!resolved.empty())
				{
					LoadTexture(inputPath, legacyMaterial, scene);
					material.BaseColorTextureIndex = FindTextureIndex(scene, resolved);
				}
			}

			if (options.UseDiagnosticSolidTexture)
			{
				material.BaseColorTextureIndex = EnsureDiagnosticSolidTexture(scene);
				material.AlphaMask = false;
				material.AlphaBlend = false;
				material.AlphaCutoff = 0.5f;
			}
			else if (options.UseDiagnosticCheckerTexture)
			{
				material.BaseColorTextureIndex = EnsureDiagnosticCheckerTexture(scene);
				material.AlphaMask = false;
				material.AlphaBlend = false;
				material.AlphaCutoff = 0.5f;
			}

			exportedMaterialIndex[materialIndex] = static_cast<int>(scene.Materials.size());
			scene.Materials.push_back(std::move(material));
		}

		// Initialize the collision output scene when requested.
		// A single untextured primitive accumulates all collision triangles.
		// The legacy engine used the raw triangle geometry for collision (smStage3d.cpp:
		// GetTriangleImact, smGetThroughPlane), so preserving full triangle fidelity here
		// is the most faithful and correct representation.
		if (options.CollisionOutput != nullptr)
		{
			options.CollisionOutput->Name = scene.Name + "_collision";
			LoadedMesh collisionMesh;
			collisionMesh.Name = scene.Name + "_collision_mesh";
			collisionMesh.Primitives.emplace_back();  // MaterialIndex = -1, no texture
			options.CollisionOutput->Meshes.push_back(std::move(collisionMesh));
			// Apply the same Y->Z coordinate rotation as the visual scene so collision
			// and visual geometry share the same coordinate space.
			LoadedNode collisionNode;
			collisionNode.Name = scene.Name + "_collision";
			collisionNode.MeshIndex = 0;
			collisionNode.Rotation[0] = -0.70710677f;
			collisionNode.Rotation[1] = 0.0f;
			collisionNode.Rotation[2] = 0.0f;
			collisionNode.Rotation[3] = 0.70710677f;
			options.CollisionOutput->Nodes.push_back(std::move(collisionNode));
		}

		LoadedMesh mesh;
		mesh.Name = scene.Name + "_mesh";

		std::map<int, std::size_t> primitiveByMaterial;

		for (const LegacyStageFace& face : faces)
		{
			const int legacyMaterialIndex = static_cast<int>(face.Vertex[3]);

			if (face.Vertex[0] >= vertices.size() || face.Vertex[1] >= vertices.size() || face.Vertex[2] >= vertices.size())
			{
				continue;
			}

			// Route collision-wall faces to the collision scene, never to the visual scene.
			// Checked before OnlyMaterialIndex so collision geometry is always excluded from
			// the visual GLB regardless of debug filter state.
			const bool faceIsCollision =
				legacyMaterialIndex >= 0 &&
				legacyMaterialIndex < static_cast<int>(isCollisionMaterial.size()) &&
				isCollisionMaterial[static_cast<std::size_t>(legacyMaterialIndex)];

			if (faceIsCollision)
			{
				if (options.CollisionOutput != nullptr)
				{
					// Append positions and normals only; no UV needed for collision geometry.
					AppendVertex(
						options.CollisionOutput->Meshes[0].Primitives[0],
						vertices[face.Vertex[0]],
						vertices[face.Vertex[1]],
						vertices[face.Vertex[2]],
						nullptr,           // no texLink — UV not needed for collision
						options.FlipWinding,
						true);             // IgnoreTexLink
				}
				continue;
			}

			if (options.OnlyMaterialIndex >= 0 && legacyMaterialIndex != options.OnlyMaterialIndex)
			{
				continue;
			}
			const int materialIndex =
				(legacyMaterialIndex >= 0 && legacyMaterialIndex < static_cast<int>(exportedMaterialIndex.size()))
				? exportedMaterialIndex[legacyMaterialIndex]
				: -1;
			std::size_t primitiveIndex = 0;

			const auto existing = primitiveByMaterial.find(materialIndex);
			if (existing == primitiveByMaterial.end())
			{
				LoadedPrimitive primitive;
				primitive.MaterialIndex = (materialIndex >= 0 && materialIndex < static_cast<int>(scene.Materials.size())) ? materialIndex : -1;
				mesh.Primitives.push_back(std::move(primitive));
				primitiveIndex = mesh.Primitives.size() - 1;
				primitiveByMaterial.emplace(materialIndex, primitiveIndex);
			}
			else
			{
				primitiveIndex = existing->second;
			}

			const LegacyTexLink* texLink = nullptr;
			if (face.TexLink && stage.TexLink)
			{
				const std::uint32_t byteOffset = face.TexLink - stage.TexLink;
				const std::uint32_t texLinkIndex = byteOffset / sizeof(LegacyTexLink);
				if (texLinkIndex < texLinks.size())
				{
					texLink = &texLinks[texLinkIndex];
				}
			}

			AppendVertex(
				mesh.Primitives[primitiveIndex],
				vertices[face.Vertex[0]],
				vertices[face.Vertex[1]],
				vertices[face.Vertex[2]],
				texLink,
				options.FlipWinding,
				options.IgnoreTexLink);
		}

		scene.Meshes.push_back(std::move(mesh));

		LoadedNode rootNode;
		rootNode.Name = scene.Name;
		rootNode.MeshIndex = 0;
		rootNode.Rotation[0] = -0.70710677f;
		rootNode.Rotation[1] = 0.0f;
		rootNode.Rotation[2] = 0.0f;
		rootNode.Rotation[3] = 0.70710677f;
		scene.Nodes.push_back(std::move(rootNode));

		return true;
	}
}
