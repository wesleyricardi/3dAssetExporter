#pragma once

#include <cstdint>

namespace AssetExporter
{
	constexpr int kLegacyMapSize = 256;
	constexpr float kLegacyFixedPointScale = 1.0f / 256.0f;
	constexpr char kStageHeader[] = "SMD Stage data Ver 0.72";
	constexpr char kModelHeader[] = "SMD Model data Ver 0.62";

	// sMATS_SCRIPT_NOTVIEW (0x0400) from smRead3d.h.
	// Applied by the "wall:" material script prefix in ASE source files.
	// Persisted in the binary SMD as smMATERIAL::UseState via smTexture.cpp:
	//   smMaterial[MatNum].UseState = aseMaterial->ScriptState;
	// At runtime, smRend3d.cpp skips rendering any face whose material has this flag:
	//   if (lpMaterial->UseState & dwMatDispMask) return NULL;  // dwMatDispMask = sMATS_SCRIPT_NOTVIEW
	// The geometry itself was kept for triangle-level collision detection (smStage3d.cpp).
	constexpr std::uint32_t kLegacyScriptNotView = 0x0400;

	struct LegacyFramePos
	{
		std::int32_t StartFrame;
		std::int32_t EndFrame;
		std::int32_t PosNum;
		std::int32_t PosCnt;
	};

	struct LegacyDataFileHeader
	{
		char Header[24];
		std::int32_t ObjCounter;
		std::int32_t MatCounter;
		std::int32_t MatFilePoint;
		std::int32_t FirstObjInfoPoint;
		std::int32_t TmFrameCounter;
		LegacyFramePos TmFrame[32];
	};

	struct LegacyPoint
	{
		std::int32_t x;
		std::int32_t y;
	};

	struct LegacyRect
	{
		std::int32_t left;
		std::int32_t top;
		std::int32_t right;
		std::int32_t bottom;
	};

	struct LegacyPoint3D
	{
		std::int32_t x;
		std::int32_t y;
		std::int32_t z;
	};

	struct LegacyStageHeader
	{
		std::uint32_t Head;
		std::uint32_t StageArea[kLegacyMapSize][kLegacyMapSize];
		std::uint32_t AreaList;
		std::int32_t AreaListCnt;
		std::int32_t MemMode;
		std::uint32_t SumCount;
		std::int32_t CalcSumCount;
		std::uint32_t Vertex;
		std::uint32_t Face;
		std::uint32_t TexLink;
		std::uint32_t Light;
		std::uint32_t MaterialGroup;
		std::uint32_t StageObject;
		std::uint32_t Material;
		std::int32_t VertexCount;
		std::int32_t FaceCount;
		std::int32_t TexLinkCount;
		std::int32_t LightCount;
		std::int32_t VertexColorCount;
		std::int32_t Contrast;
		std::int32_t Bright;
		LegacyPoint3D VectorLight;
		std::uint32_t AreaBuffer;
		std::int32_t AreaBufferSize;
		LegacyRect StageMapRect;
	};

	struct LegacyTextureHandle
	{
		char Name[64];
		char NameA[64];
		std::uint32_t D3DTexture;
		std::int32_t Width;
		std::int32_t Height;
		std::int32_t UsedTime;
		std::int32_t UseCounter;
		std::int32_t MapOpacity;
	};

	struct LegacyColor
	{
		float r;
		float g;
		float b;
	};

	struct LegacyMaterial
	{
		std::uint32_t InUse;
		std::uint32_t TextureCounter;
		std::uint32_t Texture[8];
		std::uint32_t TextureStageState[8];
		std::uint32_t TextureFormState[8];
		std::int32_t ReformTexture;
		std::int32_t MapOpacity;
		std::uint32_t TextureType;
		std::uint32_t BlendType;
		std::uint32_t Shade;
		std::uint32_t TwoSide;
		std::uint32_t SerialNum;
		LegacyColor Diffuse;
		float Transparency;
		float SelfIllum;
		std::int32_t TextureSwap;
		std::int32_t MatFrame;
		std::int32_t TextureClip;
		std::int32_t UseState;
		std::int32_t MeshState;
		std::int32_t WindMeshBottom;
		std::uint32_t AnimTexture[32];
		std::uint32_t AnimTexCounter;
		std::uint32_t FrameMask;
		std::uint32_t ShiftFrameSpeed;
		std::uint32_t AnimationFrame;
	};

	struct LegacyMaterialGroupHeader
	{
		std::uint32_t Head;
		std::uint32_t Materials;
		std::uint32_t MaterialCount;
		std::int32_t ReformTexture;
		std::int32_t MaxMaterial;
		std::int32_t LastSearchMaterial;
		char LastSearchName[64];
	};

	struct LegacyStageVertex
	{
		std::uint32_t Sum;
		std::uint32_t RenderVertex;
		std::int32_t x;
		std::int32_t y;
		std::int32_t z;
		std::int16_t DefaultColor[4];
	};

	struct LegacyTexLink
	{
		float u[3];
		float v[3];
		std::uint32_t TextureHandle;
		std::uint32_t NextTex;
	};

	struct LegacyStageFace
	{
		std::uint32_t Sum;
		std::int32_t CalcSum;
		std::uint16_t Vertex[4];
		std::uint32_t TexLink;
		std::int16_t Normal[4];
	};

	struct LegacyLight3D
	{
		std::int32_t Type;
		std::int32_t x;
		std::int32_t y;
		std::int32_t z;
		std::int32_t Range;
		std::int16_t r;
		std::int16_t g;
		std::int16_t b;
		std::int16_t Padding;
	};

	static_assert(sizeof(LegacyDataFileHeader) == 556, "Unexpected legacy file header size.");
	static_assert(sizeof(LegacyMaterialGroupHeader) == 88, "Unexpected material group size.");
	static_assert(sizeof(LegacyMaterial) == 320, "Unexpected material size.");
	static_assert(sizeof(LegacyStageVertex) == 28, "Unexpected stage vertex size.");
	static_assert(sizeof(LegacyTexLink) == 32, "Unexpected texlink size.");
	static_assert(sizeof(LegacyStageFace) == 28, "Unexpected stage face size.");
	static_assert(sizeof(LegacyLight3D) == 28, "Unexpected light size.");
}
