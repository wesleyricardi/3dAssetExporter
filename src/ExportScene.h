#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace AssetExporter
{
	struct Float2
	{
		float X = 0.0f;
		float Y = 0.0f;
	};

	struct Float3
	{
		float X = 0.0f;
		float Y = 0.0f;
		float Z = 0.0f;
	};

	struct ExportPrimitive
	{
		std::vector<Float3> Positions;
		std::vector<Float3> Normals;
		std::vector<Float2> TexCoords;
		std::vector<std::uint32_t> Indices;
		int MaterialIndex = -1;
	};

	struct ExportTexture
	{
		std::string Name;
		std::string SourcePath;
	};

	struct ExportMaterial
	{
		std::string Name;
		int BaseColorTextureIndex = -1;
		bool AlphaBlend = false;
		bool DoubleSided = false;
	};

	struct ExportNode
	{
		std::string Name;
		std::string ParentName;
		int ParentIndex = -1;
		int MeshIndex = -1;
	};

	struct ExportMesh
	{
		std::string Name;
		ExportPrimitive Primitive;
	};

	struct ExportScene
	{
		std::string SourceDirectory;
		std::vector<ExportNode> Nodes;
		std::vector<ExportMesh> Meshes;
		std::vector<ExportTexture> Textures;
		std::vector<ExportMaterial> Materials;
	};
}
