#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace AssetExporter
{
	struct LoadedTexture
	{
		std::string Name;
		std::string SourcePath;
		std::string OpacityPath;
		std::string MimeType;
		int Width = 0;
		int Height = 0;
		int Components = 0;
		std::vector<unsigned char> Pixels;
	};

	struct LoadedMaterial
	{
		std::string Name;
		int BaseColorTextureIndex = -1;
		int LightmapTextureIndex = -1;
		int LayerTextureIndex = -1;
		int Form[2] = {};
		int Operation[2] = {};
		bool DoubleSided = false;
		bool AlphaMask = false;
		bool AlphaBlend = false;
		float AlphaCutoff = 0.5f;
		float Opacity = 1.0f;
	};

	struct LoadedPrimitive
	{
		int MaterialIndex = -1;
		std::vector<float> Positions;
		std::vector<float> Normals;
		std::vector<float> TexCoords0;
		std::vector<float> TexCoords1;
		std::vector<unsigned int> Indices;
		std::vector<unsigned short> Joints0;  // 4 per vertex
		std::vector<float> Weights0;          // 4 per vertex, sum=1
	};

	struct LoadedMesh
	{
		std::string Name;
		std::vector<LoadedPrimitive> Primitives;
	};

	struct LoadedNode
	{
		std::string Name;
		int ParentIndex = -1;
		int MeshIndex = -1;
		float Translation[3] = { 0.0f, 0.0f, 0.0f };
		float Rotation[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
		float Scale[3] = { 1.0f, 1.0f, 1.0f };
		int SkinIndex = -1;
	};

	struct LoadedAnimationSampler
	{
		std::vector<float> Times;
		std::vector<float> Values;
	};

	struct LoadedAnimationChannel
	{
		int NodeIndex = -1;
		std::string Path;  // "translation", "rotation", "scale"
		LoadedAnimationSampler Sampler;
	};

	struct LoadedAnimation
	{
		std::string Name;
		std::vector<LoadedAnimationChannel> Channels;
		int InxEntry = -1;
		std::vector<int> ItemIndices; // sItem positions, -1 for unarmed
		int MotionFileIndex = 0;
		bool Loop = false;
		std::array<std::uint32_t, 4> EventTicks{};
	};

	struct LoadedScene
	{
		std::string Name = "Scene";
		struct Light { int Flags; float X, Y, Z, Range; int R, G, B; };
		std::vector<Light> Lights;
		std::vector<LoadedTexture> Textures;
		std::vector<LoadedMaterial> Materials;
		std::vector<LoadedMesh> Meshes;
		std::vector<LoadedNode> Nodes;
		std::vector<int> SkinJointNodeIndices;
		std::vector<float> InverseBindMatrices;  // 16 floats per joint, column-major
		std::vector<LoadedAnimation> Animations;
	};
}
