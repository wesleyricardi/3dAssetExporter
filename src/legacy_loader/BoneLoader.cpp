#include "BoneLoader.h"

#include "AnimationLoader.h"
#include <algorithm>
#include "BinaryReader.h"

#include <cmath>
#include <cstring>
#include <iostream>

namespace AssetExporter
{
	void ComputeInverseBindMatrix(float qx, float qy, float qz, float qw, float tx, float ty, float tz, float* mat16)
	{
		float R[3][3];
		R[0][0] = 1.0f - 2.0f * (qy * qy + qz * qz);
		R[0][1] = 2.0f * (qx * qy - qz * qw);
		R[0][2] = 2.0f * (qx * qz + qy * qw);
		R[1][0] = 2.0f * (qx * qy + qz * qw);
		R[1][1] = 1.0f - 2.0f * (qx * qx + qz * qz);
		R[1][2] = 2.0f * (qy * qz - qx * qw);
		R[2][0] = 2.0f * (qx * qz - qy * qw);
		R[2][1] = 2.0f * (qy * qz + qx * qw);
		R[2][2] = 1.0f - 2.0f * (qx * qx + qy * qy);

		// R^T (transpose)
		float RT[3][3];
		for (int i = 0; i < 3; ++i)
			for (int j = 0; j < 3; ++j)
				RT[i][j] = R[j][i];

		// -R^T * t
		float neg_RTt[3];
		neg_RTt[0] = -(RT[0][0] * tx + RT[0][1] * ty + RT[0][2] * tz);
		neg_RTt[1] = -(RT[1][0] * tx + RT[1][1] * ty + RT[1][2] * tz);
		neg_RTt[2] = -(RT[2][0] * tx + RT[2][1] * ty + RT[2][2] * tz);

		// Column-major layout
		mat16[0]  = RT[0][0]; mat16[1]  = RT[1][0]; mat16[2]  = RT[2][0]; mat16[3]  = 0.0f;
		mat16[4]  = RT[0][1]; mat16[5]  = RT[1][1]; mat16[6]  = RT[2][1]; mat16[7]  = 0.0f;
		mat16[8]  = RT[0][2]; mat16[9]  = RT[1][2]; mat16[10] = RT[2][2]; mat16[11] = 0.0f;
		mat16[12] = neg_RTt[0]; mat16[13] = neg_RTt[1]; mat16[14] = neg_RTt[2]; mat16[15] = 1.0f;
	}

	bool LoadBoneFile(
		const std::filesystem::path& bonePath,
		LoadedScene& scene,
		std::map<std::string, BoneData>& boneMap,
		std::string& error,
		const std::filesystem::path& inxPath,
		int motionFileFilter,
		int motionFileFilterMax)
	{
		BinaryReader reader(bonePath);
		if (!reader.IsOpen())
		{
			error = "Failed to open bone file: " + bonePath.string();
			return false;
		}

		LegacyDataFileHeader fileHeader = {};
		if (!reader.Read(fileHeader))
		{
			error = "Failed to read bone file header.";
			return false;
		}

		if (std::strncmp(fileHeader.Header, kModelHeader, sizeof(kModelHeader) - 1) != 0)
		{
			error = "Bone file is not an SMB/SMD model file.";
			return false;
		}

		// Objects start at FirstObjInfoPoint (file header 0x22C + ObjCounter*0x28 pre-table).
		if (!reader.SeekAbsolute(static_cast<std::size_t>(fileHeader.FirstObjInfoPoint)))
		{
			error = "Failed to seek to first bone object.";
			return false;
		}

		// Map from bone name to scene node index (for parent resolution).
		std::map<std::string, int> nameToNodeIndex;

		// Temporary list of (nodeName, parentName) for building the hierarchy after all nodes are added.
		struct BoneEntry
		{
			std::string Name;
			std::string ParentName;
			int NodeIndex = -1;
		};
		std::vector<BoneEntry> boneEntries;

		const int boneNodeBase = static_cast<int>(scene.Nodes.size());
		(void)boneNodeBase;

		for (int objIdx = 0; objIdx < fileHeader.ObjCounter; ++objIdx)
		{
			std::vector<unsigned char> objHeader(2236);
			if (!reader.ReadBytes(objHeader.data(), 2236))
			{
				error = "Failed to read bone object header.";
				return false;
			}

			auto readI32 = [&](std::size_t offset) -> std::int32_t
			{
				std::int32_t val = 0;
				std::memcpy(&val, objHeader.data() + offset, 4);
				return val;
			};
			auto readF32 = [&](std::size_t offset) -> float
			{
				float val = 0.0f;
				std::memcpy(&val, objHeader.data() + offset, 4);
				return val;
			};
			auto readI64 = [&](std::size_t offset) -> std::int64_t
			{
				return static_cast<std::int64_t>(readI32(offset));
			};

			char nodeName[33] = {};
			char nodeParent[33] = {};
			std::memcpy(nodeName,   objHeader.data() + 172, 32);
			std::memcpy(nodeParent, objHeader.data() + 204, 32);
			nodeName[32] = '\0';
			nodeParent[32] = '\0';

			const std::int32_t numVertex  = readI32(84);
			const std::int32_t numFaces   = readI32(80);
			const std::int32_t numTvFaces = readI32(92);
			const std::int32_t numRot     = readI32(684);
			const std::int32_t numPos     = readI32(688);
			const std::int32_t numScl     = readI32(692);
			const std::int32_t numUnk     = numRot;
			const bool hasPhysique        = readI32(0x10) != 0;

			// Cramer matrix at offset 304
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

			const std::int64_t denom =
				s1*s11*s6 - s11*s2*s5 - s1*s10*s7 + s10*s3*s5 + s2*s7*s9 - s3*s6*s9;

			// World-space bind pose
			const float bqx = readF32(628);
			const float bqy = readF32(632);
			const float bqz = readF32(636);
			const float bqw = readF32(640);
			const float bsx = static_cast<float>(readI32(644)) * kLegacyFixedPointScale;
			const float bsy = static_cast<float>(readI32(648)) * kLegacyFixedPointScale;
			const float bsz = static_cast<float>(readI32(652)) * kLegacyFixedPointScale;
			const float bpx = static_cast<float>(readI32(656)) * kLegacyFixedPointScale;
			const float bpy = static_cast<float>(readI32(660)) * kLegacyFixedPointScale;
			const float bpz = static_cast<float>(readI32(664)) * kLegacyFixedPointScale;

			// World position from Tm at offset 240 (D3D row-major, translation = last row).
			const float tmwx = static_cast<float>(readI32(240 + 48)) * kLegacyFixedPointScale;
			const float tmwy = static_cast<float>(readI32(240 + 52)) * kLegacyFixedPointScale;
			const float tmwz = static_cast<float>(readI32(240 + 56)) * kLegacyFixedPointScale;

			// Convert from game Z-up (3ds Max / D3D) to glTF Y-up:
			//   position  (x, y, z)       → (x,  z, -y)
			// Confirmed from smObj3d.cpp: world.y = mat._43 (game Z), world.z = mat._42 (game Y).
			const float cpx = bpx,  cpy = bpz,  cpz = -bpy;
			// smFMatrixFromQuaternion(q)=R(q), row-vector => physical rotation=R(conj(q)).
			// glTF r = conj(bq), then coord-convert C(x,y,z,w)->(x,z,-y,w) => (-bqx,-bqz,bqy,bqw).
			const float cqx = -bqx, cqy = -bqz, cqz =  bqy,  cqw = bqw;

			// Skip geometry and animation blocks.
			const std::size_t skipBytes =
				static_cast<std::size_t>(numVertex)  * 24 +
				static_cast<std::size_t>(numFaces)   * 36 +
				static_cast<std::size_t>(numTvFaces) * 32 +
				static_cast<std::size_t>(numRot)     * 20 +
				static_cast<std::size_t>(numPos)     * 16 +
				static_cast<std::size_t>(numScl)     * 16 +
				static_cast<std::size_t>(numUnk)     * 64 +
				(hasPhysique ? static_cast<std::size_t>(numVertex) * 32 : 0);

			if (skipBytes > 0 && !reader.Skip(skipBytes))
			{
				error = "Failed to skip bone object data blocks.";
				return false;
			}

			const std::string name(nodeName);
			const std::string parentName(nodeParent);

			const int nodeIndex = static_cast<int>(scene.Nodes.size());

			LoadedNode boneNode;
			boneNode.Name = name;
			boneNode.Translation[0] = cpx;
			boneNode.Translation[1] = cpy;
			boneNode.Translation[2] = cpz;
			boneNode.Rotation[0] = cqx;
			boneNode.Rotation[1] = cqy;
			boneNode.Rotation[2] = cqz;
			boneNode.Rotation[3] = cqw;
			boneNode.Scale[0] = bsx;
			boneNode.Scale[1] = bsy;
			boneNode.Scale[2] = bsz;
			std::cout << "BONE " << name
			          << "  pos=(" << cpx << "," << cpy << "," << cpz << ")"
			          << "  scale=(" << bsx << "," << bsy << "," << bsz << ")\n";
			scene.Nodes.push_back(std::move(boneNode));

			BoneData bd;
			bd.NodeIndex = nodeIndex;
			bd.s1  = s1;  bd.s2  = s2;  bd.s3  = s3;  bd.s4  = s4;
			bd.s5  = s5;  bd.s6  = s6;  bd.s7  = s7;  bd.s8  = s8;
			bd.s9  = s9;  bd.s10 = s10; bd.s11 = s11; bd.s12 = s12;
			bd.denom = denom;
			bd.wx = cpx; bd.wy = cpy; bd.wz = cpz;
			bd.qx = cqx; bd.qy = cqy; bd.qz = cqz; bd.qw = cqw;
			bd.sx = bsx; bd.sy = bsy; bd.sz = bsz;
			bd.tmwx = tmwx; bd.tmwy = tmwy; bd.tmwz = tmwz;

			// If the bone's own position (offset 656) matches the Tm world position (offset 288),
			// the quaternion at offset 628 is world-space rotation (biped rig bones).
			// For non-biped bones these positions differ (bpx is local, tmwx is world).
			{
				const float drx = bpx - tmwx, dry = bpy - tmwy, drz = bpz - tmwz;
				bd.usesWorldRot = (drx*drx + dry*dry + drz*drz) < 1.0f;
			}

			boneMap[name] = bd;
			nameToNodeIndex[name] = nodeIndex;

			BoneEntry entry;
			entry.Name = name;
			entry.ParentName = parentName;
			entry.NodeIndex = nodeIndex;
			boneEntries.push_back(std::move(entry));

			// Track which node indices belong to this skin.
			scene.SkinJointNodeIndices.push_back(nodeIndex);
		}

		// Resolve parent indices.
		for (const BoneEntry& entry : boneEntries)
		{
			if (!entry.ParentName.empty())
			{
				const auto it = nameToNodeIndex.find(entry.ParentName);
				if (it != nameToNodeIndex.end() && it->second != entry.NodeIndex)
				{
					scene.Nodes[static_cast<std::size_t>(entry.NodeIndex)].ParentIndex = it->second;
				}
			}
		}

		// Build nodeIndex -> BoneData pointer for Tm world position lookups.
		std::map<int, const BoneData*> nodeToBoneData;
		for (const auto& kv : boneMap)
			nodeToBoneData[kv.second.NodeIndex] = &kv.second;

		// Compute worldBinds: use Tm world positions directly; accumulate LOCAL rotations.
		struct WorldBind { float tx, ty, tz, qx, qy, qz, qw; };
		std::map<int, WorldBind> worldBinds;
		bool anyProgress = true;
		while (anyProgress)
		{
			anyProgress = false;
			for (const int ni : scene.SkinJointNodeIndices)
			{
				if (worldBinds.count(ni)) continue;
				const LoadedNode& nd = scene.Nodes[static_cast<std::size_t>(ni)];
				const int pi = nd.ParentIndex;
				const BoneData* bd = nodeToBoneData.count(ni) ? nodeToBoneData[ni] : nullptr;
				if (!bd) continue;
				// Tm world position (game Z-up -> glTF Y-up: x,z,-y).
				const float wx = bd->tmwx;
				const float wy = bd->tmwz;
				const float wz = -bd->tmwy;
				if (pi < 0 || bd->usesWorldRot)
				{
					// Root bone OR biped bone: nd.Rotation (bq*) IS world rotation -- use directly.
					worldBinds[ni] = { wx, wy, wz,
					                    nd.Rotation[0], nd.Rotation[1], nd.Rotation[2], nd.Rotation[3] };
					anyProgress = true;
				}
				else if (worldBinds.count(pi))
				{
					// Non-biped child: bq* is local rotation -- accumulate via parent world.
					const WorldBind& pw = worldBinds[pi];
					const float lqx = nd.Rotation[0], lqy = nd.Rotation[1], lqz = nd.Rotation[2], lqw = nd.Rotation[3];
					const float wqx = pw.qw*lqx + pw.qx*lqw + pw.qy*lqz - pw.qz*lqy;
					const float wqy = pw.qw*lqy - pw.qx*lqz + pw.qy*lqw + pw.qz*lqx;
					const float wqz = pw.qw*lqz + pw.qx*lqy - pw.qy*lqx + pw.qz*lqw;
					const float wqw = pw.qw*lqw - pw.qx*lqx - pw.qy*lqy - pw.qz*lqz;
					worldBinds[ni] = { wx, wy, wz, wqx, wqy, wqz, wqw };
					anyProgress = true;
				}
			}
		}

		// For biped bones (usesWorldRot=true) that have a parent:
		// nd.Rotation currently holds the world rotation (bq*), but glTF requires local rotation.
		// Derive local = conj(parent_world) * child_world.
		for (const int ni : scene.SkinJointNodeIndices)
		{
			if (!worldBinds.count(ni)) continue;
			LoadedNode& nd2 = scene.Nodes[static_cast<std::size_t>(ni)];
			const int pi2 = nd2.ParentIndex;
			const BoneData* bd2 = nodeToBoneData.count(ni) ? nodeToBoneData[ni] : nullptr;
			if (!bd2 || !bd2->usesWorldRot || pi2 < 0 || !worldBinds.count(pi2)) continue;
			const WorldBind& pw2 = worldBinds[pi2];
			const WorldBind& cw2 = worldBinds[ni];
			// local = conj(parent_world) * child_world
			const float pqx = -pw2.qx, pqy = -pw2.qy, pqz = -pw2.qz, pqw = pw2.qw;
			float lrx = pqw*cw2.qx + pqx*cw2.qw + pqy*cw2.qz - pqz*cw2.qy;
			float lry = pqw*cw2.qy - pqx*cw2.qz + pqy*cw2.qw + pqz*cw2.qx;
			float lrz = pqw*cw2.qz + pqx*cw2.qy - pqy*cw2.qx + pqz*cw2.qw;
			float lrw = pqw*cw2.qw - pqx*cw2.qx - pqy*cw2.qy - pqz*cw2.qz;
			const float lrLen = std::sqrt(lrx*lrx + lry*lry + lrz*lrz + lrw*lrw);
			if (lrLen > 0.0001f) { lrx/=lrLen; lry/=lrLen; lrz/=lrLen; lrw/=lrLen; }
			nd2.Rotation[0] = lrx; nd2.Rotation[1] = lry; nd2.Rotation[2] = lrz; nd2.Rotation[3] = lrw;
		}

		// Update node local translations to match Tm world positions.
		// local[i] = R^{-1}(world_parent_rot) * (world[i] - world[parent])
		for (const int ni : scene.SkinJointNodeIndices)
		{
			if (!worldBinds.count(ni)) continue;
			LoadedNode& nd2 = scene.Nodes[static_cast<std::size_t>(ni)];
			const int pi2 = nd2.ParentIndex;
			const WorldBind& wb = worldBinds[ni];
			if (pi2 < 0)
			{
				nd2.Translation[0] = wb.tx;
				nd2.Translation[1] = wb.ty;
				nd2.Translation[2] = wb.tz;
			}
			else if (worldBinds.count(pi2))
			{
				const WorldBind& pw2 = worldBinds[pi2];
				const float dx = wb.tx - pw2.tx;
				const float dy = wb.ty - pw2.ty;
				const float dz = wb.tz - pw2.tz;
				// R^T(pw2.q) * diff = inverse rotation applied to diff
				const float pqx = pw2.qx, pqy = pw2.qy, pqz = pw2.qz, pqw = pw2.qw;
				nd2.Translation[0] = (1-2*(pqy*pqy+pqz*pqz))*dx + 2*(pqx*pqy+pqz*pqw)*dy + 2*(pqx*pqz-pqy*pqw)*dz;
				nd2.Translation[1] = 2*(pqx*pqy-pqz*pqw)*dx + (1-2*(pqx*pqx+pqz*pqz))*dy + 2*(pqy*pqz+pqx*pqw)*dz;
				nd2.Translation[2] = 2*(pqx*pqz+pqy*pqw)*dx + 2*(pqy*pqz-pqx*pqw)*dy + (1-2*(pqx*pqx+pqy*pqy))*dz;
			}
		}

		scene.InverseBindMatrices.resize(scene.SkinJointNodeIndices.size() * 16, 0.0f);
		for (std::size_t ji = 0; ji < scene.SkinJointNodeIndices.size(); ++ji)
		{
			const int ni = scene.SkinJointNodeIndices[ji];
			const auto wt = worldBinds.find(ni);
			if (wt == worldBinds.end()) continue;
			ComputeInverseBindMatrix(
				wt->second.qx, wt->second.qy, wt->second.qz, wt->second.qw,
				wt->second.tx, wt->second.ty, wt->second.tz,
				scene.InverseBindMatrices.data() + ji * 16);
		}

		// Read animation keyframes from a second pass over the SMB file.
		// We need to re-read the file to get keyframe data since we skipped it above.
		BinaryReader animReader(bonePath);
		if (!animReader.IsOpen())
		{
			// Non-fatal: no animation data.
			return true;
		}

		LegacyDataFileHeader animHeader = {};
		if (!animReader.Read(animHeader))
		{
			return true;
		}

		if (!animReader.SeekAbsolute(static_cast<std::size_t>(animHeader.FirstObjInfoPoint)))
		{
			return true;
		}

		// Animation keyframes in the SMB file are in LOCAL space (parent-relative).
		// TmPrevRot[i] stores the absolute LOCAL rotation matrix at keyframe i,
		// built via smFMatrixFromQuaternion which produces the column-vector rotation matrix R(q).
		// The engine applies it as v x M (D3D row-vector), which is equivalent to
		// the column-vector rotation R(conj(q)) applied to v.
		// Therefore the glTF local quaternion = conj(q_file) = raw smFQuaternionFromMatrix extraction.
		// After coord-convert C (game Z-up -> glTF Y-up): gltf_local = C(conj(q_file)).
		// This holds for both root and child bones -- no world propagation is needed.

		struct LocalKeyRot { float t; float qx, qy, qz, qw; };  // glTF local, Y-up
		struct LocalKeyPos { float t; float px, py, pz; };
		std::map<int, std::vector<LocalKeyRot>> nodeLocalRotKeys;
		std::map<int, std::vector<LocalKeyPos>> nodeLocalPosKeys;

		// Helper: extract quaternion from smFMATRIX (row-major, 16 floats).
		// The matrix is D3D row-vector style M=R^T(q_file), so this returns conj(q_file).
		// Callers must conjugate the result to recover q_file before applying coord-convert.
		auto extractQuat = [](const float m[16], float& qx, float& qy, float& qz, float& qw)
		{
		    const float trace = m[0] + m[5] + m[10];

		    if (trace > 0.0f)
		    {
		        float s = std::sqrt(trace + 1.0f) * 2.0f;
		        qw = 0.25f * s;
		        qx = (m[9] - m[6]) / s;
		        qy = (m[2] - m[8]) / s;
		        qz = (m[4] - m[1]) / s;
		    }
		    else if (m[0] > m[5] && m[0] > m[10])
		    {
		        float s = std::sqrt(1.0f + m[0] - m[5] - m[10]) * 2.0f;
		        qw = (m[9] - m[6]) / s;
		        qx = 0.25f * s;
		        qy = (m[1] + m[4]) / s;
		        qz = (m[2] + m[8]) / s;
		    }
		    else if (m[5] > m[10])
		    {
		        float s = std::sqrt(1.0f + m[5] - m[0] - m[10]) * 2.0f;
		        qw = (m[2] - m[8]) / s;
		        qx = (m[1] + m[4]) / s;
		        qy = 0.25f * s;
		        qz = (m[6] + m[9]) / s;
		    }
		    else
		    {
		        float s = std::sqrt(1.0f + m[10] - m[0] - m[5]) * 2.0f;
		        qw = (m[4] - m[1]) / s;
		        qx = (m[2] + m[8]) / s;
		        qy = (m[6] + m[9]) / s;
		        qz = 0.25f * s;
		    }

		    float len = std::sqrt(qx*qx + qy*qy + qz*qz + qw*qw);
		    if (len > 0.0001f)
		    {
		        qx /= len;
		        qy /= len;
		        qz /= len;
		        qw /= len;
		    }
		};

		for (int objIdx = 0; objIdx < animHeader.ObjCounter; ++objIdx)
		{
			std::vector<unsigned char> objHeader(2236);
			if (!animReader.ReadBytes(objHeader.data(), 2236)) break;

			auto readI32Anim = [&](std::size_t offset) -> std::int32_t
			{
				std::int32_t val = 0;
				std::memcpy(&val, objHeader.data() + offset, 4);
				return val;
			};

			char nodeName[33] = {};
			std::memcpy(nodeName, objHeader.data() + 172, 32);
			nodeName[32] = '\0';

			const std::int32_t numVertex  = readI32Anim(84);
			const std::int32_t numFaces   = readI32Anim(80);
			const std::int32_t numTvFaces = readI32Anim(92);
			const std::int32_t numRot     = readI32Anim(684);
			const std::int32_t numPos     = readI32Anim(688);
			const std::int32_t numScl     = readI32Anim(692);
			const bool hasPhysique        = readI32Anim(0x10) != 0;

			const std::size_t geomBytes =
				static_cast<std::size_t>(numVertex)  * 24 +
				static_cast<std::size_t>(numFaces)   * 36 +
				static_cast<std::size_t>(numTvFaces) * 32;
			if (geomBytes > 0 && !animReader.Skip(geomBytes)) break;

			const std::string name(nodeName);
			const auto nodeIt = nameToNodeIndex.find(name);
			const int nodeIdx = (nodeIt != nameToNodeIndex.end()) ? nodeIt->second : -1;

			// TmRot: int32 frame + float x,y,z,w (20 bytes each).
			// We only need the frame times here; actual rotations come from TmPrevRot below.
			std::vector<float> rotTimes;
			if (numRot > 0)
			{
				bool ok = true;
				for (std::int32_t ki = 0; ki < numRot && ok; ++ki)
				{
					std::int32_t frameTick = 0;
					float dummy = 0.0f;
					ok = animReader.Read(frameTick)
					  && animReader.Read(dummy) && animReader.Read(dummy)
					  && animReader.Read(dummy) && animReader.Read(dummy);
					if (ok && nodeIdx >= 0)
						rotTimes.push_back(static_cast<float>(frameTick) / 4800.0f);
				}
				if (!ok) break;
			}

			// TmPos: int32 frame + float x,y,z (16 bytes each) -- absolute LOCAL positions.
			if (numPos > 0 && nodeIdx >= 0)
			{
				auto& posKeys = nodeLocalPosKeys[nodeIdx];
				bool ok = true;
				for (std::int32_t ki = 0; ki < numPos && ok; ++ki)
				{
					std::int32_t frameTick = 0;
					float kpx = 0.0f, kpy = 0.0f, kpz = 0.0f;
					ok = animReader.Read(frameTick)
					  && animReader.Read(kpx) && animReader.Read(kpy) && animReader.Read(kpz);
					if (ok)
						// Convert game Z-up -> glTF Y-up: (x,y,z) -> (x,z,-y)
						posKeys.push_back({ static_cast<float>(frameTick) / 4800.0f,
							kpx, kpz, -kpy });
				}
				if (!ok) break;
			}
			else if (numPos > 0)
			{
				if (!animReader.Skip(static_cast<std::size_t>(numPos) * 16)) break;
			}

			// Scale keyframes: skip
			if (numScl > 0 && !animReader.Skip(static_cast<std::size_t>(numScl) * 16)) break;

			// TmPrevRot: numRot * smFMATRIX (64 bytes each) -- absolute LOCAL rotation matrices (game space).
			// extractQuat returns raw conj(q_file) = the column-vector rotation quaternion.
			// Apply coord-convert C(qx,qy,qz,qw) -> (qx, qz, -qy, qw) to get glTF local directly.
			if (numRot > 0 && nodeIdx >= 0 && !rotTimes.empty())
			{
				auto& rotKeys = nodeLocalRotKeys[nodeIdx];
				bool ok = true;
				for (std::int32_t ki = 0; ki < numRot && ok; ++ki)
				{
					float mat[16];
					for (int mi = 0; mi < 16 && ok; ++mi)
						ok = animReader.Read(mat[mi]);
					if (!ok) break;

					float gqx, gqy, gqz, gqw;
					extractQuat(mat, gqx, gqy, gqz, gqw);

					if (static_cast<std::size_t>(ki) < rotTimes.size())
					{
						// TmPrevRot is D3D row-vector M=R^T(q_file); extractQuat returns conj(q_file).
						// glTF needs q_file: conjugate raw then coord-convert C(x,y,z,w)->(x,z,-y,w).
						// C(conj(raw)) = (-gqx, -gqz, gqy, gqw).
						float qx = -gqx;
						float qy = -gqz;
						float qz =  gqy;
						float qw =  gqw;

						// Maintain sign continuity to avoid interpolation over the long arc.
						if (!rotKeys.empty())
						{
							const LocalKeyRot& prev = rotKeys.back();
							const float dot =
								prev.qx * qx +
								prev.qy * qy +
								prev.qz * qz +
								prev.qw * qw;

							if (dot < 0.0f)
							{
								qx = -qx;
								qy = -qy;
								qz = -qz;
								qw = -qw;
							}
						}

						rotKeys.push_back({
							rotTimes[static_cast<std::size_t>(ki)],
							qx, qy, qz, qw
						});
					}
				}
				if (!ok) break;
			}
			else if (numRot > 0)
			{
				if (!animReader.Skip(static_cast<std::size_t>(numRot) * 64)) break;
			}

			// Physique block
			if (hasPhysique && numVertex > 0)
			{
				if (!animReader.Skip(static_cast<std::size_t>(numVertex) * 32)) break;
			}
		}

		// --- Determine animation clips ---
		// Try to read clip ranges from a .inx file (binary smMODELINFO).
		// If none available, export the whole timeline as one clip.
		std::filesystem::path resolvedInx = inxPath;
		if (resolvedInx.empty())
			resolvedInx = FindInxNear(bonePath);

		std::vector<AnimClip> clips = ReadAnimClipsFromInx(resolvedInx);

		// Legacy runtime adjusts INX clip frame ranges when the SMB contains a merged
		// timeline (smPAT3D::TmFrame[]). character.cpp does:
		//   sframe = AnimPat->TmFrame[MotionFrame - 1].StartFrame / 160;
		//   MotionInfo[cnt].StartFrame += sframe;
		//   MotionInfo[cnt].EndFrame   += sframe;
		//
		// Without this offset, clips from merged base SMBs point into the wrong part
		// of the global timeline, which produces cut / mixed / misnamed animations.
		if (fileHeader.TmFrameCounter > 0)
		{
			for (AnimClip& clip : clips)
			{
				if (clip.MotionFileIdx <= 0 || clip.MotionFileIdx > fileHeader.TmFrameCounter)
					continue;

				const LegacyFramePos& framePos =
					fileHeader.TmFrame[static_cast<std::size_t>(clip.MotionFileIdx - 1)];
				const float timeOffsetSec =
					static_cast<float>(framePos.StartFrame) / 4800.0f;

				clip.StartSec += timeOffsetSec;
				clip.EndSec += timeOffsetSec;
			}
		}

		// Apply MotionFileFilter.
		// When MotionFileFilterMax >= 0, keep clips in the inclusive range.
		// Otherwise keep only the exact MotionFileIdx.
		if (motionFileFilter >= 0)
		{
			clips.erase(
				std::remove_if(clips.begin(), clips.end(),
					[motionFileFilter, motionFileFilterMax](const AnimClip& c)
					{
						if (motionFileFilterMax >= motionFileFilter)
							return c.MotionFileIdx < motionFileFilter || c.MotionFileIdx > motionFileFilterMax;
						return c.MotionFileIdx != motionFileFilter;
					}),
				clips.end());
		}

		if (clips.empty())
		{
			// Fallback: single clip covering the whole timeline.
			float maxT = 0.0f;
			for (const auto& [ni, keys] : nodeLocalRotKeys)
				for (const auto& k : keys)
					maxT = std::max(maxT, k.t);
			for (const auto& [ni, keys] : nodeLocalPosKeys)
				for (const auto& k : keys)
					maxT = std::max(maxT, k.t);

			AnimClip whole;
			whole.Name     = bonePath.stem().string();
			whole.StartSec = 0.0f;
			whole.EndSec   = maxT;
			whole.Loop     = false;
			clips.push_back(std::move(whole));
		}
		else
		{
			std::cout << "INX clips loaded from " << resolvedInx.filename().string() << ":\n";
			for (const AnimClip& c : clips)
				std::cout << "  " << c.Name << "  " << c.StartSec << "s - " << c.EndSec << "s"
				          << (c.Loop ? " LOOP" : "") << "\n";
		}

		// Helper: find the last keyframe at or before time t in a sorted list.
		// Returns the index, or -1 if none found.
		auto lastKeyAtOrBefore = [](const std::vector<LocalKeyRot>& keys, float t) -> int
		{
			int result = -1;
			for (int ki = 0; ki < static_cast<int>(keys.size()); ++ki)
			{
				if (keys[static_cast<std::size_t>(ki)].t <= t + 1e-5f)
					result = ki;
				else
					break;
			}
			return result;
		};

		// Helper: remove keyframes with non-strictly-increasing timestamps.
		// Duplicate timestamps arise when two adjacent ticks round to the same float32
		// after division by 4800, or when the prepended t=0 frame coincides with the
		// first real keyframe. The GLTF spec requires strictly increasing input times.
		auto deduplicateTimes = [](std::vector<LocalKeyRot>& keys)
		{
			std::vector<LocalKeyRot> out;
			float lastT = -1.0f;
			for (const LocalKeyRot& kf : keys)
			{
				if (kf.t > lastT + 1e-7f)
				{
					out.push_back(kf);
					lastT = kf.t;
				}
			}
			keys = std::move(out);
		};

		auto deduplicatePosTimes = [](std::vector<LocalKeyPos>& keys)
		{
			std::vector<LocalKeyPos> out;
			float lastT = -1.0f;
			for (const LocalKeyPos& kf : keys)
			{
				if (kf.t > lastT + 1e-7f)
				{
					out.push_back(kf);
					lastT = kf.t;
				}
			}
			keys = std::move(out);
		};

		// --- Emit one LoadedAnimation per clip ---
		for (const AnimClip& clip : clips)
		{
			LoadedAnimation anim;
			anim.Name = clip.Name;
			anim.InxEntry = clip.EntryIndex;
			anim.Loop = clip.Loop;
			anim.EventTicks = clip.EventTicks;

			const float clipStart = clip.StartSec;
			const float clipEnd   = clip.EndSec;

			for (const BoneEntry& bentry : boneEntries)
			{
				const int ni = bentry.NodeIndex;
				const LoadedNode& bindNode = scene.Nodes[static_cast<std::size_t>(ni)];

				// --- Rotation channel ---
				const auto rotIt = nodeLocalRotKeys.find(ni);
				if (rotIt != nodeLocalRotKeys.end() && !rotIt->second.empty())
				{
					const auto& allKeys = rotIt->second;

					// Collect keyframes inside [clipStart, clipEnd].
					std::vector<LocalKeyRot> clipped;
					for (const LocalKeyRot& kf : allKeys)
					{
						if (kf.t >= clipStart - 1e-5f && kf.t <= clipEnd + 1e-5f)
							clipped.push_back({ kf.t - clipStart, kf.qx, kf.qy, kf.qz, kf.qw });
					}

					// If first clipped keyframe is not at t=0, prepend the pose at clipStart.
					if (clipped.empty() || clipped.front().t > 1e-5f)
					{
						// Find last keyframe at or before clipStart in the full timeline.
						int idx = lastKeyAtOrBefore(allKeys, clipStart);
						float bqx, bqy, bqz, bqw;
						if (idx >= 0)
						{
							bqx = allKeys[static_cast<std::size_t>(idx)].qx;
							bqy = allKeys[static_cast<std::size_t>(idx)].qy;
							bqz = allKeys[static_cast<std::size_t>(idx)].qz;
							bqw = allKeys[static_cast<std::size_t>(idx)].qw;
						}
						else
						{
							bqx = bindNode.Rotation[0];
							bqy = bindNode.Rotation[1];
							bqz = bindNode.Rotation[2];
							bqw = bindNode.Rotation[3];
						}
						// Ensure same hemisphere as the first real keyframe in this clip.
						if (!clipped.empty())
						{
							const float dot = bqx*clipped[0].qx + bqy*clipped[0].qy +
							                  bqz*clipped[0].qz + bqw*clipped[0].qw;
							if (dot < 0.0f) { bqx=-bqx; bqy=-bqy; bqz=-bqz; bqw=-bqw; }
						}
						clipped.insert(clipped.begin(), { 0.0f, bqx, bqy, bqz, bqw });
					}

					// Remove duplicate timestamps (float32 precision / clip boundary artifacts).
					deduplicateTimes(clipped);

					if (!clipped.empty())
					{
						LoadedAnimationChannel rotChan;
						rotChan.NodeIndex = ni;
						rotChan.Path = "rotation";
						for (const LocalKeyRot& kf : clipped)
						{
							rotChan.Sampler.Times.push_back(kf.t);
							rotChan.Sampler.Values.push_back(kf.qx);
							rotChan.Sampler.Values.push_back(kf.qy);
							rotChan.Sampler.Values.push_back(kf.qz);
							rotChan.Sampler.Values.push_back(kf.qw);
						}
						anim.Channels.push_back(std::move(rotChan));
					}
				}

				// --- Translation channel ---
				const auto posIt = nodeLocalPosKeys.find(ni);
				if (posIt != nodeLocalPosKeys.end() && !posIt->second.empty())
				{
					const auto& allPos = posIt->second;
					std::vector<LocalKeyPos> clippedPos;
					for (const LocalKeyPos& kf : allPos)
					{
						if (kf.t >= clipStart - 1e-5f && kf.t <= clipEnd + 1e-5f)
							clippedPos.push_back({ kf.t - clipStart, kf.px, kf.py, kf.pz });
					}

					// Remove duplicate timestamps.
					deduplicatePosTimes(clippedPos);

					if (!clippedPos.empty())
					{
						LoadedAnimationChannel posChan;
						posChan.NodeIndex = ni;
						posChan.Path = "translation";
						for (const LocalKeyPos& kf : clippedPos)
						{
							posChan.Sampler.Times.push_back(kf.t);
							posChan.Sampler.Values.push_back(kf.px);
							posChan.Sampler.Values.push_back(kf.py);
							posChan.Sampler.Values.push_back(kf.pz);
						}
						anim.Channels.push_back(std::move(posChan));
					}
				}
			}

			if (!anim.Channels.empty())
				scene.Animations.push_back(std::move(anim));
		}

		return true;
	}
}
