#include "ModelLoader.h"

#include "TextureLoader.h"
#include "PathResolver.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iostream>
#include <map>

namespace AssetExporter
{
	namespace
	{
		struct Corner
		{
			std::size_t Primitive, Offset;
			std::array<float, 3> Normal;
			float Weight;
		};

		// Group by original SMD vertex, before UV/material splits. Never weld
		// coincident but disconnected parts or vertices from different objects.
		void SmoothCorners(LoadedMesh& mesh, const std::vector<std::vector<Corner>>& groups,
			const LegacyAssetLoadOptions& options)
		{
			const bool legacy = options.Normals == NormalMode::Legacy;
			const float limit = std::cos(options.SmoothAngle * 0.01745329252f);
			for (const auto& group : groups)
			{
				if (group.size() < 2) continue;
				// SetGNormals gives each incident unit face normal equal weight.
				// Smooth uses the angle at each corner to reduce triangulation bias.
				for (const auto& dest : group)
				{
					std::array<float, 3> sum{};
					for (const auto& src : group)
					{
						const auto& a = src.Normal;
						const auto& b = dest.Normal;
						if (!legacy && a[0]*b[0]+a[1]*b[1]+a[2]*b[2] < limit - 1e-6f) continue;
						for (int c = 0; c < 3; ++c) sum[c] += a[c] * src.Weight;
					}
					const float len = std::sqrt(sum[0]*sum[0]+sum[1]*sum[1]+sum[2]*sum[2]);
					if (len < 1e-6f) continue;
					auto& out = mesh.Primitives[dest.Primitive].Normals;
					for (int c = 0; c < 3; ++c) out[dest.Offset + c] = sum[c] / len;
				}
			}
		}

		// The legacy renderer alpha-tests TGA tools and armor while still writing
		// depth. glTF BLEND can instead show the inside of a solid object. Only
		// infer a cutout when intermediate alpha is confined to its feathered edge.
		void ClassifyModelAlpha(LoadedMaterial& material, const LoadedScene& scene)
		{
			if (!material.AlphaBlend || material.Opacity != 1.0f || material.BaseColorTextureIndex < 0)
				return;
			const auto& image = scene.Textures[material.BaseColorTextureIndex];
			if (image.Components != 4 || image.Width < 3 || image.Height < 3 ||
				_stricmp(std::filesystem::path(image.SourcePath).extension().string().c_str(), ".tga") != 0)
				return;

			constexpr int cutoff = 60; // smRENDER3D::AlphaTestDepth
			const auto alpha = [&](int x, int y) {
				return image.Pixels[(static_cast<std::size_t>(y) * image.Width + x) * 4 + 3];
			};
			bool solid = false, cutout = false;
			for (int y = 0; y < image.Height; ++y)
			{
				for (int x = 0; x < image.Width; ++x)
				{
					const int a = alpha(x, y);
					if (a == 255) { solid = true; continue; }
					if (a < cutoff) { cutout = true; continue; }
					// Some exporter-generated TGAs have a one-pixel, nearly
					// opaque border even on otherwise completely solid surfaces.
					if (a >= 204 && (x == 0 || y == 0 || x == image.Width - 1 || y == image.Height - 1))
						continue;
					bool edge = false;
					for (int v = std::max(0, y - 2); !edge && v <= std::min(y + 2, image.Height - 1); ++v)
						for (int u = std::max(0, x - 2); u <= std::min(x + 2, image.Width - 1); ++u)
							if (alpha(u, v) < cutoff) { edge = true; break; }
					if (!edge) return; // A translucent region, not a cutout.
				}
			}
			if (!solid) return;
			material.AlphaBlend = false;
			material.AlphaMask = cutout;
			material.AlphaCutoff = cutoff / 255.0f;
		}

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
		const std::map<std::string, BoneData>& boneMap,
		const std::vector<std::string>& secondaryObjects)
	{
		scene.Name = inputPath.stem().string();

		// Models and stages store the same material table, including Name/NameA pairs.
		std::vector<ParsedMaterial> modelMats;
		if (!reader.SeekAbsolute(static_cast<std::size_t>(fileHeader.MatFilePoint)))
		{
			error = "Failed to seek to model material data.";
			return false;
		}
		if (!LoadMaterialGroup(reader, fileHeader.MatCounter, modelMats, error))
		{
			return false;
		}

		// Some renamed one-material items (itBC225/228) still point to the
		// old TGA for both color and alpha. Never replace a valid reference.
		if (options.ItemLocalSpace && modelMats.size() == 1 && modelMats[0].TextureNames.size() == 1)
		{
			auto& base = modelMats[0].TextureNames.front();
			auto& masks = modelMats[0].TextureAlphaNames;
			const auto ext = std::filesystem::path(base).extension().string();
			auto sibling = inputPath;
			sibling.replace_extension(ext);
			if ((_stricmp(ext.c_str(), ".tga") == 0 || _stricmp(ext.c_str(), ".bmp") == 0) &&
				ResolveLegacyPath(inputPath, base).empty() && std::filesystem::is_regular_file(sibling))
			{
				std::cerr << "[item] Missing " << base << ", using " << sibling.string() << "\n";
				if (!masks.empty() && _stricmp(masks.front().c_str(), base.c_str()) == 0)
					masks.front() = sibling.filename().string();
				base = sibling.filename().string();
			}
		}

		std::vector<int> exportedMatIndex(modelMats.size(), -1);
		auto loadMaterial = [&](std::size_t mi)
		{
			exportedMatIndex[mi] = static_cast<int>(scene.Materials.size());
			scene.Materials.push_back(LoadSurfaceMaterial(inputPath, modelMats[mi], mi, scene, options));
			ClassifyModelAlpha(scene.Materials.back(), scene);
		};
		// Rigid map objects can carry the entire map's material table,
		// including stale filenames in slots never used by this object.
		if (!options.StageObject)
			for (std::size_t mi = 0; mi < modelMats.size(); ++mi)
				if (options.OnlyMaterialIndex < 0 || static_cast<int>(mi) == options.OnlyMaterialIndex)
					loadMaterial(mi);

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
			const std::int32_t numTexLinks = readI32(92);
			const std::uint32_t texLinkBase = static_cast<std::uint32_t>(readI32(12));
			if (numTexLinks < 0)
			{
				error = "Invalid model texlink count.";
				return false;
			}
			const std::int32_t numRot     = readI32(684);
			const std::int32_t numPos     = readI32(688);
			const std::int32_t numScl     = readI32(692);
			const std::int32_t numUnk     = numRot; // numunk == numrot per smdreader.cpp
			const bool hasPhysique        = readI32(0x10) != 0;
			if ((options.ItemLocalSpace || options.StageObject) && hasPhysique)
			{
				error = "Expected a rigid item, found a skinned mesh: " + inputPath.string();
				return false;
			}

			// Tail data sizes following the geometry blocks (excluding physique, handled separately).
			const std::size_t animTailBytes =
				static_cast<std::size_t>(numRot) * 20 +
				static_cast<std::size_t>(numPos) * 16 +
				static_cast<std::size_t>(numScl) * 16 +
				static_cast<std::size_t>(numUnk) * 64;

			char objectName[33] = {};
			std::memcpy(objectName, objHeader.data() + 172, 32);
			const bool secondary = std::any_of(secondaryObjects.begin(), secondaryObjects.end(),
				[&](const std::string& name) { return _stricmp(name.c_str(), objectName) == 0; });
			if (secondary || numVertex <= 0 || numFaces <= 0)
			{
				// Even skipped LODs have a complete set of data blocks.
				const std::size_t skipSize =
					static_cast<std::size_t>(numVertex) * 24 +
					static_cast<std::size_t>(numFaces) * 36 +
					static_cast<std::size_t>(numTexLinks) * sizeof(LegacyTexLink) +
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

			// Faces can have zero or multiple texture layers. Their saved pointers
			// reference the object's texlink table, not the face ordinal.
			std::vector<LegacyTexLink> texLinks;
			if (!reader.ReadVector(texLinks, static_cast<std::size_t>(numTexLinks)))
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
			std::vector<std::vector<Corner>> groups;
			if (options.Normals != NormalMode::Flat) groups.resize(numVertex);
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

				// RenderD3D skips empty slots. A missing file or an animated
				// texture is different from a slot with no texture references.
				if (!options.IncludeHiddenFaces && localMat >= 0 && localMat < static_cast<int>(modelMats.size()))
				{
					const auto& header = modelMats[localMat].Header;
					if (header.TextureCounter == 0 && header.AnimTexCounter == 0)
						continue;
				}

				if (options.StageObject && localMat < static_cast<int>(modelMats.size()) && exportedMatIndex[localMat] < 0)
					loadMaterial(localMat);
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
					// smPAT3D::SetFrame copies the parent's world matrix for a linked
					// tool. Applying the object's inverse bind here would shift the grip.
					if (options.ItemLocalSpace || options.StageObject)
					{
						std::int32_t xyz[3];
						std::memcpy(xyz, vertData.data() + static_cast<std::size_t>(vi) * 24, sizeof(xyz));
						for (int c = 0; c < 3; ++c)
							pts[k][c] = xyz[c] * kLegacyFixedPointScale;
						continue;
					}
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

				// Only the first layer supplies TEXCOORD_0. Never dereference a
				// serialized address or let a missing link shift subsequent faces.
				std::uint32_t texLinkAddress = 0;
				std::memcpy(&texLinkAddress, faceData.data() + faceOff + 32, sizeof(texLinkAddress));
				const auto* texLink = options.IgnoreTexLink ? nullptr : ResolveTexLink(texLinks, texLinkBase, texLinkAddress);
				const bool hasLightmap = exportedIdx >= 0 && scene.Materials[exportedIdx].LightmapTextureIndex >= 0;
				const auto* second = hasLightmap && texLink ? ResolveTexLink(texLinks, texLinkBase, texLink->NextTex) : nullptr;

				for (std::size_t k = 0; k < 3; ++k)
				{
					// Convert from game Z-up to glTF Y-up: (x, y, z) → (x, z, -y)
					prim.Positions.push_back(pts[k][0]);
					prim.Positions.push_back(pts[k][2]);
					prim.Positions.push_back(-pts[k][1]);

					if (!groups.empty())
					{
						float weight = 1.0f;
						if (options.Normals == NormalMode::Smooth)
						{
							float dot = 0;
							for (int c = 0; c < 3; ++c)
								dot += (pts[(k+1)%3][c]-pts[k][c]) * (pts[(k+2)%3][c]-pts[k][c]);
							weight = std::atan2(nlen, dot);
						}
						groups[verts[k]].push_back({primIdx, prim.Normals.size(), {nx, nz, -ny}, weight});
					}
					prim.Normals.push_back(nx);
					prim.Normals.push_back(nz);
					prim.Normals.push_back(-ny);

					if (texLink)
					{
						prim.TexCoords0.push_back(texLink->u[k]);
						prim.TexCoords0.push_back(texLink->v[k]);
					}
					else
					{
						static constexpr float kFallbackUVs[3][2] = { {0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 1.0f} };
						prim.TexCoords0.push_back(kFallbackUVs[k][0]);
						prim.TexCoords0.push_back(kFallbackUVs[k][1]);
					}

					if (hasLightmap)
					{
						const auto uv = prim.TexCoords0.size() - 2;
						prim.TexCoords1.push_back(second ? second->u[k] : prim.TexCoords0[uv]);
						prim.TexCoords1.push_back(second ? second->v[k] : prim.TexCoords0[uv + 1]);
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
			if (!groups.empty()) SmoothCorners(mesh, groups, options);
			if (options.StageObject && !mesh.Primitives.empty())
			{
				// Preserve the SMD pivot. Animated objects must not share one
				// mesh across independently moving nodes.
				auto& node = scene.Nodes.at(objIdx);
				mesh.Name = node.Name + "_mesh";
				node.MeshIndex = static_cast<int>(scene.Meshes.size());
				scene.Meshes.push_back(std::move(mesh));
				mesh = {};
				primitiveByMaterial.clear();
			}
		}

		if (options.StageObject && !scene.Meshes.empty()) return true;
		if (std::none_of(mesh.Primitives.begin(), mesh.Primitives.end(),
			[](const LoadedPrimitive& p) { return !p.Indices.empty(); }))
		{
			error = "No renderable triangles in " + inputPath.string() +
				(hasBones ? ". Check material and LOD filters." : ". For skinned models supply --bones <file.smb>.");
			return false;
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
