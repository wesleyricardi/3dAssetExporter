#include "BoneLoader.h"

#include "AnimationLoader.h"
#include <algorithm>
#include "BinaryReader.h"

#include <array>
#include <cmath>
#include <cstring>
#include <iostream>

namespace AssetExporter
{
	namespace
	{
		// Adjacent motion pieces may have different poses at the same tick.
		// Slice the key array before sampling either clip boundary.
		struct Key
		{
			int tick;
			std::array<float, 4> value;
		};

		struct Track
		{
			std::vector<Key> keys;
			std::array<LegacyFramePos, 32> segments{};
		};

		struct NodeTracks
		{
			Track rotation, translation, scale;
		};

		std::array<float, 4> Interpolate(const Key& a, const Key& b, int tick, bool rotation)
		{
			const float t = static_cast<float>(tick - a.tick) / (b.tick - a.tick);
			float left = 1 - t, right = t;
			if (rotation)
			{
				float dot = 0;
				for (int i = 0; i < 4; ++i)
					dot += a.value[i] * b.value[i];
				// Shortest-arc slerp, with normalized linear interpolation for close keys.
				if (std::abs(dot) < 0.9995f)
				{
					const float angle = std::acos(std::abs(dot));
					left = std::sin(left * angle) / std::sin(angle);
					right = std::sin(right * angle) / std::sin(angle);
				}
				if (dot < 0) right = -right;
			}
			std::array<float, 4> result{};
			float norm = 0;
			for (int i = 0; i < 4; ++i)
			{
				result[i] = left * a.value[i] + right * b.value[i];
				norm += result[i] * result[i];
			}
			if (rotation && norm > 0)
				for (float& v : result) v /= std::sqrt(norm);
			return result;
		}

		void AppendTrack(LoadedAnimation& animation, int node, const Track& track,
			const char* path, int segment, int start, int end)
		{
			if (track.keys.empty() || end < start) return;
			auto first = track.keys.begin();
			auto last = track.keys.end();
			if (segment >= 0)
			{
				const auto& range = track.segments[segment];
				if (range.PosCnt <= 0 || range.PosNum < 0 ||
					static_cast<std::size_t>(range.PosNum) + range.PosCnt > track.keys.size())
					return; // Use the node's static pose for a segment with no keys.
				first += range.PosNum;
				last = first + range.PosCnt;
			}

			const bool rotation = std::strcmp(path, "rotation") == 0;
			LoadedAnimationChannel channel;
			channel.NodeIndex = node;
			channel.Path = path;
			auto& times = channel.Sampler.Times;
			auto& values = channel.Sampler.Values;
			auto emit = [&](int tick, const std::array<float, 4>& value)
			{
				const float time = (tick - start) / 4800.0f;
				if (!times.empty() && time <= times.back()) return;
				times.push_back(time);
				values.insert(values.end(), value.begin(), value.begin() + (rotation ? 4 : 3));
			};
			auto after = [&](int tick)
			{
				return std::upper_bound(first, last, tick,
					[](int t, const Key& k) { return t < k.tick; });
			};
			auto boundary = [&](int tick)
			{
				auto next = after(tick);
				if (next == first) return first->value;
				const auto& prev = *(next - 1);
				if (next == last || prev.tick == tick) return prev.value;
				return Interpolate(prev, *next, tick, rotation);
			};
			emit(start, boundary(start));
			for (auto it = after(start); it != last && it->tick < end; ++it)
				emit(it->tick, it->value);
			emit(end, boundary(end));
			animation.Channels.push_back(std::move(channel));
		}
	}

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
		int motionFileFilterMax, bool stageObject)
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
			boneNode.Scale[1] = bsz;
			boneNode.Scale[2] = bsy;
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

			// Rigid stages use the same file for tracks and meshes. Names can
			// repeat, so only hierarchy references require a unique name.
			boneMap[stageObject ? std::to_string(objIdx) : name] = bd;
			if (stageObject && nameToNodeIndex.count(name))
			{
				nameToNodeIndex[name] = -1;
				scene.Nodes[nodeIndex].Name += "_" + std::to_string(objIdx);
			}
			else nameToNodeIndex[name] = nodeIndex;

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
				if (stageObject && it != nameToNodeIndex.end() && it->second < 0)
				{
					error = "Ambiguous stage parent: " + entry.ParentName;
					return false;
				}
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

		std::map<int, NodeTracks> tracks;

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
			const int nodeIdx = stageObject ? objIdx : ((nodeIt != nameToNodeIndex.end()) ? nodeIt->second : -1);

			// TmRot: int32 frame + float x,y,z,w (20 bytes each).
			// We only need the frame times here; actual rotations come from TmPrevRot below.
			std::vector<int> rotTimes;
			if (nodeIdx >= 0)
			{
				auto& node = tracks[nodeIdx];
				const auto* ranges = objHeader.data() + 696;
				constexpr std::size_t bytes = 32 * sizeof(LegacyFramePos);
				std::memcpy(node.rotation.segments.data(), ranges, bytes);
				std::memcpy(node.translation.segments.data(), ranges + bytes, bytes);
				std::memcpy(node.scale.segments.data(), ranges + 2 * bytes, bytes);
			}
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
						rotTimes.push_back(frameTick);
				}
				if (!ok) break;
			}

			// TmPos: int32 frame + float x,y,z (16 bytes each) -- absolute LOCAL positions.
			if (numPos > 0 && nodeIdx >= 0)
			{
				auto& posKeys = tracks[nodeIdx].translation.keys;
				bool ok = true;
				for (std::int32_t ki = 0; ki < numPos && ok; ++ki)
				{
					std::int32_t frameTick = 0;
					float kpx = 0.0f, kpy = 0.0f, kpz = 0.0f;
					ok = animReader.Read(frameTick)
					  && animReader.Read(kpx) && animReader.Read(kpy) && animReader.Read(kpz);
					if (ok)
						// Convert game Z-up -> glTF Y-up: (x,y,z) -> (x,z,-y)
						posKeys.push_back({ frameTick, { kpx, kpz, -kpy } });
				}
				if (!ok) break;
			}
			else if (numPos > 0)
			{
				if (!animReader.Skip(static_cast<std::size_t>(numPos) * 16)) break;
			}

			// Absolute local scale replaces the static scale. Reorder Y/Z
			// without negating a scale component during basis conversion.
			for (int k = 0; k < numScl; ++k)
			{
				std::int32_t key[4];
				if (!animReader.Read(key))
				{
					error = "Truncated scale track for " + name;
					return false;
				}
				if (nodeIdx >= 0)
					tracks[nodeIdx].scale.keys.push_back({ key[0], {
						key[1] * kLegacyFixedPointScale, key[3] * kLegacyFixedPointScale,
						key[2] * kLegacyFixedPointScale } });
			}

			// TmPrevRot: numRot * smFMATRIX (64 bytes each) -- absolute LOCAL rotation matrices (game space).
			// extractQuat returns raw conj(q_file) = the column-vector rotation quaternion.
			// Apply coord-convert C(qx,qy,qz,qw) -> (qx, qz, -qy, qw) to get glTF local directly.
			if (numRot > 0 && nodeIdx >= 0 && !rotTimes.empty())
			{
				auto& rotKeys = tracks[nodeIdx].rotation.keys;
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
							const auto& prev = rotKeys.back().value;
							const float dot =
								prev[0] * qx +
								prev[1] * qy +
								prev[2] * qz +
								prev[3] * qw;

							if (dot < 0.0f)
							{
								qx = -qx;
								qy = -qy;
								qz = -qz;
								qw = -qw;
							}
						}

						rotKeys.push_back({
							rotTimes[static_cast<std::size_t>(ki)], { qx, qy, qz, qw }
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
		if (!stageObject && resolvedInx.empty())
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
		const int segmentCount = std::clamp(fileHeader.TmFrameCounter, 0, 32);
		if (segmentCount > 0)
		{
			for (AnimClip& clip : clips)
			{
				if (clip.MotionFileIdx <= 0 || clip.MotionFileIdx > segmentCount)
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
			int maxTick = 0;
			for (const auto& [index, node] : tracks)
				for (const auto* track : { &node.rotation, &node.translation, &node.scale })
					for (const auto& key : track->keys)
						maxTick = std::max(maxTick, key.tick);

			AnimClip whole;
			whole.Name     = bonePath.stem().string();
			whole.StartSec = 0.0f;
			whole.EndSec   = maxTick / 4800.0f;
			whole.Loop     = stageObject;
			if (stageObject)
			{
				// smPAT3D::AddObject prefers the last position key, then rotation.
				int last = 0;
				for (const auto& pair : tracks)
				{
					const auto& node = pair.second;
					if (!node.translation.keys.empty()) last = std::max(last, node.translation.keys.back().tick);
					else if (!node.rotation.keys.empty()) last = std::max(last, node.rotation.keys.back().tick);
				}
				if (last > 0) whole.EndSec = last / 4800.0f;
			}
			clips.push_back(std::move(whole));
		}
		else
		{
			std::cout << "INX clips loaded from " << resolvedInx.filename().string() << ":\n";
			for (const AnimClip& c : clips)
				std::cout << "  " << c.Name << "  " << c.StartSec << "s - " << c.EndSec << "s"
				          << (c.Loop ? " LOOP" : "") << "\n";
		}

		// --- Emit one LoadedAnimation per clip ---
		for (const AnimClip& clip : clips)
		{
			LoadedAnimation anim;
			anim.Name = clip.Name;
			anim.InxEntry = clip.EntryIndex;
			anim.ItemIndices = clip.ItemIndices;
			anim.MotionFileIndex = clip.MotionFileIdx;
			anim.Loop = clip.Loop;
			anim.EventTicks = clip.EventTicks;

			const int start = static_cast<int>(std::lround(clip.StartSec * 4800.0));
			const int end = static_cast<int>(std::lround(clip.EndSec * 4800.0));
			const int segment = clip.MotionFileIdx > 0 && clip.MotionFileIdx <= segmentCount
				? clip.MotionFileIdx - 1 : -1;
			for (const auto& [index, node] : tracks)
			{
				AppendTrack(anim, index, node.rotation, "rotation", segment, start, end);
				AppendTrack(anim, index, node.translation, "translation", segment, start, end);
				AppendTrack(anim, index, node.scale, "scale", segment, start, end);
			}

			// smSTAGE_OBJECT::Draw advances by two ticks per millisecond.
			if (stageObject)
				for (auto& channel : anim.Channels)
					for (float& time : channel.Sampler.Times) time *= 4800.0f / 2000.0f;
			if (!anim.Channels.empty())
				scene.Animations.push_back(std::move(anim));
		}

		return true;
	}
}
