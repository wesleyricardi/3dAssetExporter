#include "ModelLoader.h"

#include "PathResolver.h"
#include "TextureLoader.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>

namespace AssetExporter
{
	namespace
	{
		// Decode a vertex position using Cramer's rule matrix.
		// Vertex data layout: 24 bytes per vertex, first 12 bytes are int32 x,y,z.
		std::array<float, 3> DecodeCramerVertex(
			const std::vector<unsigned char>& vd,
			std::int32_t vi,
			std::int64_t ms1, std::int64_t ms2, std::int64_t ms3, std::int64_t ms4,
			std::int64_t ms5, std::int64_t ms6, std::int64_t ms7, std::int64_t ms8,
			std::int64_t ms9, std::int64_t ms10, std::int64_t ms11, std::int64_t ms12,
			std::int64_t mDenom)
		{
			std::int32_t rx, ry, rz;
			const std::size_t base = static_cast<std::size_t>(vi) * 24;
			std::memcpy(&rx, vd.data() + base + 0, 4);
			std::memcpy(&ry, vd.data() + base + 4, 4);
			std::memcpy(&rz, vd.data() + base + 8, 4);

			const std::int64_t res1 = rx, res2 = ry, res3 = rz;
			std::int64_t v1 = 0, v2 = 0, v3 = 0;
			if (mDenom != 0)
			{
				v1 = -((res2*ms11*ms2 - res2*ms10*ms3 - res1*ms11*ms6 + res1*ms10*ms7 - res3*ms2*ms7 + res3*ms3*ms6 + ms12*ms2*ms7 - ms12*ms3*ms6 - ms11*ms2*ms8 + ms11*ms4*ms6 + ms10*ms3*ms8 - ms10*ms4*ms7) << 8) / mDenom;
				v2 = ((res2*ms1*ms11 - res1*ms11*ms5 - res3*ms1*ms7 + res3*ms3*ms5 - res2*ms3*ms9 + res1*ms7*ms9 + ms1*ms12*ms7 - ms12*ms3*ms5 - ms1*ms11*ms8 + ms11*ms4*ms5 + ms3*ms8*ms9 - ms4*ms7*ms9) << 8) / mDenom;
				v3 = -((res2*ms1*ms10 - res1*ms10*ms5 - res3*ms1*ms6 + res3*ms2*ms5 - res2*ms2*ms9 + res1*ms6*ms9 + ms1*ms12*ms6 - ms12*ms2*ms5 - ms1*ms10*ms8 + ms10*ms4*ms5 + ms2*ms8*ms9 - ms4*ms6*ms9) << 8) / mDenom;
			}
			return { float(v1) / 256.0f, float(v2) / 256.0f, float(v3) / 256.0f };
		}
	}

	bool LoadModel(
		const std::filesystem::path& inputPath,
		const LegacyDataFileHeader& fileHeader,
		BinaryReader& reader,
		LoadedScene& scene,
		std::string& error,
		const LegacyAssetLoadOptions& options,
		const std::map<std::string, BoneData>& boneMap)
	{
		scene.Name = inputPath.stem().string();

		// MatFilePoint points to the LegacyMaterialGroupHeader; skip it to reach the first material.
		if (!reader.SeekAbsolute(static_cast<std::size_t>(fileHeader.MatFilePoint) + sizeof(LegacyMaterialGroupHeader)))
		{
			error = "Failed to seek to model material data.";
			return false;
		}

		// Each material entry: 320-byte LegacyMaterial + 4-byte extra size + extra bytes.
		// The first null-terminated string in the extra block is the texture path.
		struct ModelMaterialEntry
		{
			LegacyMaterial Header = {};
			std::string TexturePath;
		};

		std::vector<ModelMaterialEntry> modelMats(static_cast<std::size_t>(fileHeader.MatCounter));
		for (int mi = 0; mi < fileHeader.MatCounter; ++mi)
		{
			ModelMaterialEntry& mm = modelMats[static_cast<std::size_t>(mi)];
			if (!reader.Read(mm.Header))
			{
				error = "Failed to read model material header.";
				return false;
			}

			std::int32_t extraSize = 0;
			if (!reader.Read(extraSize) || extraSize < 0)
			{
				error = "Failed to read model material extra size.";
				return false;
			}

			if (extraSize > 0)
			{
				std::vector<char> extraData(static_cast<std::size_t>(extraSize), '\0');
				if (!reader.ReadBytes(extraData.data(), extraData.size()))
				{
					error = "Failed to read model material extra data.";
					return false;
				}
				// First null-terminated string in the extra block is the relative texture path,
				// e.g. "Image\sinImage\Items\DropItem\itWP126.tga".
				mm.TexturePath.assign(extraData.data(), strnlen(extraData.data(), static_cast<std::size_t>(extraSize)));
			}
		}

		// Build LoadedMaterial entries and load textures.
		// After this loop the reader is positioned at the first geometry object
		// (MatFilePoint + sum_of_material_sizes).
		std::vector<int> exportedMatIndex(modelMats.size(), -1);
		for (std::size_t mi = 0; mi < modelMats.size(); ++mi)
		{
			if (options.OnlyMaterialIndex >= 0 && static_cast<int>(mi) != options.OnlyMaterialIndex)
			{
				continue;
			}

			const ModelMaterialEntry& mm = modelMats[mi];

			std::string baseExtension;
			if (!mm.TexturePath.empty())
			{
				baseExtension = std::filesystem::path(mm.TexturePath).extension().string();
				std::transform(baseExtension.begin(), baseExtension.end(), baseExtension.begin(),
					[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			}

			LoadedMaterial mat;
			mat.Name = "material_" + std::to_string(mi);
			if (!mm.TexturePath.empty())
			{
				mat.Name = std::filesystem::path(mm.TexturePath).stem().string();
			}

			// AlphaMask (GLTF MASK): only when the material's alpha-test flag is explicitly set.
			// The alpha-test decision belongs to the per-material MapOpacity flag.
			//
			// AlphaBlend (GLTF BLEND): only for blend modes that drive blending via the texture alpha
			// channel. Per D3D render states in smrend3d.cpp:
			//   BLEND_ALPHA (1): SrcAlpha/InvSrcAlpha  -- standard alpha transparency; exact GLTF BLEND match.
			//   BLEND_LAMP  (4): SrcAlpha/One  -- additive alpha glow. NOT BLEND: in D3D additive means
			//     the pixel is painted ON TOP with strength=alpha (background shows THROUGH but NOT
			//     because the surface is transparent -- it is always opaque). GLTF BLEND would make the
			//     surface see-through (alpha=50 -> 80% transparent), which is visually wrong for armor
			//     glow parts. Export as OPAQUE; the additive glow is lost but the mesh stays solid.
			//   BLEND_COLOR (2): SrcColor/InvSrcColor  -- RGB modulation, not alpha-driven -> OPAQUE.
			//   BLEND_SHADOW(3): Zero/SrcColor         -- darkens background by RGB -> OPAQUE.
			//   BLEND_ADDCOLOR(5): SrcColor/One        -- additive RGB -> OPAQUE.
			//   BLEND_INVSHADOW(6): Zero/InvSrcColor   -- brightens by RGB inverse -> OPAQUE.
			// Only BLEND_ALPHA (1) maps cleanly to GLTF BLEND: both use SrcAlpha/InvSrcAlpha.
			mat.AlphaMask = mm.Header.MapOpacity != 0;
			const bool modelTextureCanHaveAlpha = (baseExtension == ".tga");
			mat.AlphaBlend = !mat.AlphaMask && (mm.Header.BlendType == 1 /* BLEND_ALPHA */) && modelTextureCanHaveAlpha;
			mat.AlphaCutoff = 60.0f / 255.0f;
			mat.DoubleSided = mm.Header.TwoSide != 0;

			if (!mm.TexturePath.empty())
			{
				ParsedMaterial pm;
				pm.Header = mm.Header;
				pm.TextureNames.push_back(mm.TexturePath);
				pm.TextureAlphaNames.push_back("");

				const std::filesystem::path resolved = ResolveLegacyPath(inputPath, mm.TexturePath);
				if (!resolved.empty())
				{
					LoadTexture(inputPath, pm, scene);
					mat.BaseColorTextureIndex = FindTextureIndex(scene, resolved);
				}
			}

			if (options.UseDiagnosticSolidTexture)
			{
				mat.BaseColorTextureIndex = EnsureDiagnosticSolidTexture(scene);
				mat.AlphaMask = false;
				mat.AlphaBlend = false;
				mat.AlphaCutoff = 0.5f;
			}
			else if (options.UseDiagnosticCheckerTexture)
			{
				mat.BaseColorTextureIndex = EnsureDiagnosticCheckerTexture(scene);
				mat.AlphaMask = false;
				mat.AlphaBlend = false;
				mat.AlphaCutoff = 0.5f;
			}

			exportedMatIndex[mi] = static_cast<int>(scene.Materials.size());
			scene.Materials.push_back(std::move(mat));
		}

		// Object geometry. After reading all material blocks the stream is positioned
		// directly at the first 2236-byte object header.
		LoadedMesh mesh;
		mesh.Name = scene.Name + "_mesh";
		std::map<int, std::size_t> primitiveByMaterial;

		const bool hasBones = !boneMap.empty();

		for (int objIdx = 0; objIdx < fileHeader.ObjCounter; ++objIdx)
		{
			// Each object begins with a fixed 2236-byte header block.
			std::vector<unsigned char> objHeader(2236);
			if (!reader.ReadBytes(objHeader.data(), 2236))
			{
				error = "Failed to read model object header.";
				return false;
			}

			// Helper to read a little-endian int32 from the header buffer.
			auto readI32 = [&](std::size_t offset) -> std::int32_t
			{
				std::int32_t val = 0;
				std::memcpy(&val, objHeader.data() + offset, 4);
				return val;
			};
			auto readI64 = [&](std::size_t offset) -> std::int64_t
			{
				return static_cast<std::int64_t>(readI32(offset));
			};

			// Geometry counts from the object header (offsets confirmed against smdreader.cpp).
			const std::int32_t numVertex  = readI32(84);
			const std::int32_t numFaces   = readI32(80);
			const std::int32_t numTvFaces = readI32(92);
			const std::int32_t numRot     = readI32(684);
			const std::int32_t numPos     = readI32(688);
			const std::int32_t numScl     = readI32(692);
			const std::int32_t numUnk     = numRot; // numunk == numrot per smdreader.cpp
			const bool hasPhysique        = readI32(0x10) != 0;

			// Tail data sizes following the geometry blocks (excluding physique, handled separately).
			const std::size_t animTailBytes =
				static_cast<std::size_t>(numRot) * 20 +
				static_cast<std::size_t>(numPos) * 16 +
				static_cast<std::size_t>(numScl) * 16 +
				static_cast<std::size_t>(numUnk) * 64;

			if (numVertex <= 0 || numFaces <= 0)
			{
				// Object has no geometry; skip its data sections.
				const std::size_t skipSize =
					static_cast<std::size_t>(numVertex) * 24 +
					static_cast<std::size_t>(numFaces) * 36 +
					static_cast<std::size_t>(numTvFaces) * 32 +
					animTailBytes +
					(hasPhysique ? static_cast<std::size_t>(numVertex) * 32 : 0);
				if (skipSize > 0)
				{
					reader.Skip(skipSize);
				}
				continue;
			}

			// Cramer's-rule matrix. The 4x4 int32 matrix starts at objHeader+304 (row-major,
			// 4 bytes per element, 16 bytes per row). Naming follows smdreader.cpp exactly
			// so the formulas below are a direct transcription.
			const std::int64_t s1  = readI64(304 +  0);
			const std::int64_t s2  = readI64(304 + 16);
			const std::int64_t s3  = readI64(304 + 32);
			const std::int64_t s4  = readI64(304 + 48);
			const std::int64_t s5  = readI64(304 +  4);
			const std::int64_t s6  = readI64(304 + 20);
			const std::int64_t s7  = readI64(304 + 36);
			const std::int64_t s8  = readI64(304 + 52);
			const std::int64_t s9  = readI64(304 +  8);
			const std::int64_t s10 = readI64(304 + 24);
			const std::int64_t s11 = readI64(304 + 40);
			const std::int64_t s12 = readI64(304 + 56);

			const std::int64_t denomSelf =
				s1*s11*s6 - s11*s2*s5 - s1*s10*s7 + s10*s3*s5 + s2*s7*s9 - s3*s6*s9;

			// Read vertex data (24 bytes each).
			std::vector<unsigned char> vertData(static_cast<std::size_t>(numVertex) * 24);
			if (!reader.ReadBytes(vertData.data(), vertData.size()))
			{
				error = "Failed to read model vertex data.";
				return false;
			}

			// Read face data (36 bytes each).
			std::vector<unsigned char> faceData(static_cast<std::size_t>(numFaces) * 36);
			if (!reader.ReadBytes(faceData.data(), faceData.size()))
			{
				error = "Failed to read model face data.";
				return false;
			}

			// Read texlink data (32 bytes each, one per face).
			std::vector<unsigned char> tvData(static_cast<std::size_t>(numTvFaces) * 32);
			if (numTvFaces > 0 && !reader.ReadBytes(tvData.data(), tvData.size()))
			{
				error = "Failed to read model texlink data.";
				return false;
			}

			// Skip animation keyframes.
			if (animTailBytes > 0 && !reader.Skip(animTailBytes))
			{
				error = "Failed to skip model animation data.";
				return false;
			}

			// Read or skip physique block.
			std::vector<char> physiqueNames;
			if (hasPhysique && numVertex > 0)
			{
				physiqueNames.resize(static_cast<std::size_t>(numVertex) * 32, '\0');
				if (!reader.ReadBytes(physiqueNames.data(), physiqueNames.size()))
				{
					error = "Failed to read model physique data.";
					return false;
				}
			}

			// Emit one triangle per face, grouped by material index.
			for (std::int32_t fi = 0; fi < numFaces; ++fi)
			{
				const std::size_t faceOff = static_cast<std::size_t>(fi) * 36;
				std::uint16_t vi0, vi1, vi2;
				std::int16_t mtlid;
				std::memcpy(&vi0,   faceData.data() + faceOff + 0, 2);
				std::memcpy(&vi1,   faceData.data() + faceOff + 2, 2);
				std::memcpy(&vi2,   faceData.data() + faceOff + 4, 2);
				std::memcpy(&mtlid, faceData.data() + faceOff + 6, 2);

				if (vi0 >= static_cast<std::uint32_t>(numVertex) ||
					vi1 >= static_cast<std::uint32_t>(numVertex) ||
					vi2 >= static_cast<std::uint32_t>(numVertex))
				{
					continue;
				}

				const int localMat = static_cast<int>(mtlid);
				if (options.OnlyMaterialIndex >= 0 && localMat != options.OnlyMaterialIndex)
				{
					continue;
				}

				const int exportedIdx =
					(localMat >= 0 && localMat < static_cast<int>(exportedMatIndex.size()))
					? exportedMatIndex[static_cast<std::size_t>(localMat)]
					: -1;

				std::size_t primIdx = 0;
				const auto it = primitiveByMaterial.find(exportedIdx);
				if (it == primitiveByMaterial.end())
				{
					LoadedPrimitive prim;
					prim.MaterialIndex = exportedIdx;
					mesh.Primitives.push_back(std::move(prim));
					primIdx = mesh.Primitives.size() - 1;
					primitiveByMaterial.emplace(exportedIdx, primIdx);
				}
				else
				{
					primIdx = it->second;
				}

				// Decode each of the 3 vertices for this face.
				const std::uint16_t verts[3] = { vi0, vi1, vi2 };
				std::array<std::array<float, 3>, 3> pts;
				std::array<int, 3> jointIndices = { -1, -1, -1 };

				for (int k = 0; k < 3; ++k)
				{
					const std::uint16_t vi = verts[k];
					bool decodedWithBone = false;

					if (hasPhysique && hasBones && !physiqueNames.empty())
					{
						char boneName[33] = {};
						std::memcpy(boneName, physiqueNames.data() + static_cast<std::size_t>(vi) * 32, 32);
						boneName[32] = '\0';

						const auto boneIt = boneMap.find(std::string(boneName));
						if (boneIt != boneMap.end())
						{
							const BoneData& bd = boneIt->second;
							pts[static_cast<std::size_t>(k)] = DecodeCramerVertex(
								vertData, vi,
								bd.s1, bd.s2, bd.s3, bd.s4,
								bd.s5, bd.s6, bd.s7, bd.s8,
								bd.s9, bd.s10, bd.s11, bd.s12,
								bd.denom);
							jointIndices[k] = bd.NodeIndex;
							decodedWithBone = true;
						}
					}

					if (!decodedWithBone)
					{
						pts[static_cast<std::size_t>(k)] = DecodeCramerVertex(
							vertData, vi,
							s1, s2, s3, s4,
							s5, s6, s7, s8,
							s9, s10, s11, s12,
							denomSelf);
					}
				}

				// Sanity-check decoded positions. A near-singular Cramer matrix (det ~0 but != 0)
				// produces extreme position values for some vertices while others land near the
				// origin. Those faces appear as visible spikes in the exported mesh. Skip any
				// face where a decoded vertex coordinate exceeds a generous bound.
				constexpr float kMaxReasonablePos = 100000.0f;
				{
					bool posOk = true;
					for (int k2 = 0; k2 < 3 && posOk; ++k2)
						for (int c = 0; c < 3 && posOk; ++c)
							if (std::abs(pts[k2][c]) > kMaxReasonablePos) posOk = false;
					if (!posOk) continue;
				}

				// Flat normal from cross product AB x AC.
				const float abx = pts[1][0] - pts[0][0], aby = pts[1][1] - pts[0][1], abz = pts[1][2] - pts[0][2];
				const float acx = pts[2][0] - pts[0][0], acy = pts[2][1] - pts[0][1], acz = pts[2][2] - pts[0][2];
				float nx = aby * acz - abz * acy;
				float ny = abz * acx - abx * acz;
				float nz = abx * acy - aby * acx;
				const float nlen = std::sqrt(nx * nx + ny * ny + nz * nz);
				if (nlen > 0.000001f)
				{
					nx /= nlen;
					ny /= nlen;
					nz /= nlen;
				}
				else
				{
					// Zero-area face: all 3 vertices at the same position.
					// Invisible -- skip rather than emit a degenerate triangle.
					continue;
				}

				LoadedPrimitive& prim = mesh.Primitives[primIdx];
				const unsigned int baseIdx = static_cast<unsigned int>(prim.Positions.size() / 3);

				for (std::size_t k = 0; k < 3; ++k)
				{
					// Convert from game Z-up to glTF Y-up: (x, y, z) → (x, z, -y)
					prim.Positions.push_back(pts[k][0]);
					prim.Positions.push_back(pts[k][2]);
					prim.Positions.push_back(-pts[k][1]);

					prim.Normals.push_back(nx);
					prim.Normals.push_back(nz);
					prim.Normals.push_back(-ny);

					if (fi < numTvFaces && !options.IgnoreTexLink)
					{
						float u, v;
						std::memcpy(&u, tvData.data() + static_cast<std::size_t>(fi) * 32 + k * 4,       4);
						std::memcpy(&v, tvData.data() + static_cast<std::size_t>(fi) * 32 + 12 + k * 4, 4);
						prim.TexCoords0.push_back(u);
						prim.TexCoords0.push_back(v);
					}
					else
					{
						static constexpr float kFallbackUVs[3][2] = { {0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 1.0f} };
						prim.TexCoords0.push_back(kFallbackUVs[k][0]);
						prim.TexCoords0.push_back(kFallbackUVs[k][1]);
					}

					if (hasPhysique && hasBones)
					{
						// Map jointIndex to a position in SkinJointNodeIndices for the JOINTS_0 attribute.
						unsigned short jointSlot = 0;
						const int ji = jointIndices[k];
						if (ji >= 0)
						{
							for (std::size_t si = 0; si < scene.SkinJointNodeIndices.size(); ++si)
							{
								if (scene.SkinJointNodeIndices[si] == ji)
								{
									jointSlot = static_cast<unsigned short>(si);
									break;
								}
							}
						}
						prim.Joints0.push_back(jointSlot);
						prim.Joints0.push_back(0);
						prim.Joints0.push_back(0);
						prim.Joints0.push_back(0);
						prim.Weights0.push_back(1.0f);
						prim.Weights0.push_back(0.0f);
						prim.Weights0.push_back(0.0f);
						prim.Weights0.push_back(0.0f);
					}
				}

				prim.Indices.push_back(baseIdx + 0);
				prim.Indices.push_back(baseIdx + (options.FlipWinding ? 2u : 1u));
				prim.Indices.push_back(baseIdx + (options.FlipWinding ? 1u : 2u));
			}
		}

		scene.Meshes.push_back(std::move(mesh));

		LoadedNode rootNode;
		rootNode.Name = scene.Name;
		rootNode.MeshIndex = static_cast<int>(scene.Meshes.size()) - 1;
		if (hasBones && !scene.SkinJointNodeIndices.empty())
		{
			rootNode.SkinIndex = 0;
		}
		scene.Nodes.push_back(std::move(rootNode));

		return true;
	}
}
