#include "Pch.h"
#include "smLib3d/smd3d.h"

class smCHAR;

LPDIRECT3DDEVICE9 d3ddev = nullptr;
smRENDER3D smRender;
int smScreenWidth = 800;
int smScreenHeight = 600;
int GeoResult_X = 0;
int GeoResult_Y = 0;
int GeoResult_Z = 0;

DWORD GetSpeedSum(char* szName)
{
	DWORD cnt = 0;
	DWORD sum1 = 0;
	DWORD sum2 = 0;
	DWORD dwSum = 0;

	while (true)
	{
		const BYTE ch = static_cast<BYTE>(szName[cnt]);
		if (ch == 0)
			break;

		if (ch >= 'a' && ch <= 'z')
		{
			sum2 += (ch - 0x20) * (cnt + 1);
			dwSum += (ch - 0x20) * (cnt * cnt);
		}
		else
		{
			sum2 += ch * (cnt + 1);
			dwSum += ch * (cnt * cnt);
		}

		++cnt;
	}

	sum1 = cnt;
	return (dwSum << 24) | (sum1 << 16) | sum2;
}

smPAT3D* smASE_GetPhysique()
{
	return nullptr;
}

void smASE_SetPhysique(smPAT3D*)
{
}

smPAT3D* smASE_ReadBone(char*)
{
	return nullptr;
}

smPAT3D* smASE_Read(char*, char*)
{
	return nullptr;
}

char* smFindFile(char* szfile, char* FileExt, DWORD* lpFileLen)
{
	static char resolvedPath[MAX_PATH] = {0};
	if (!szfile)
		return nullptr;

	lstrcpynA(resolvedPath, szfile, MAX_PATH);

	if (!PathFileExistsA(resolvedPath) && FileExt)
	{
		char alternatePath[MAX_PATH] = {0};
		lstrcpynA(alternatePath, szfile, MAX_PATH);
		char* extension = strrchr(alternatePath, '.');
		if (extension)
			*extension = '\0';
		lstrcatA(alternatePath, FileExt);
		if (PathFileExistsA(alternatePath))
			lstrcpynA(resolvedPath, alternatePath, MAX_PATH);
	}

	if (!PathFileExistsA(resolvedPath))
		return nullptr;

	if (lpFileLen)
	{
		WIN32_FILE_ATTRIBUTE_DATA fileData = {};
		if (GetFileAttributesExA(resolvedPath, GetFileExInfoStandard, &fileData))
			*lpFileLen = fileData.nFileSizeLow;
		else
			*lpFileLen = 0;
	}

	return resolvedPath;
}

char* SetDirectoryFromFile(char* filename)
{
	static char directory[MAX_PATH] = {0};
	if (!filename)
		return nullptr;

	lstrcpynA(directory, filename, MAX_PATH);
	for (int index = lstrlenA(directory) - 1; index >= 0; --index)
	{
		if (directory[index] == '\\' || directory[index] == '/')
		{
			directory[index + 1] = '\0';
			return directory;
		}
	}

	directory[0] = '\0';
	return directory;
}

void GetMoveLocation(int x, int y, int z, int, int, int)
{
	GeoResult_X = x;
	GeoResult_Y = y;
	GeoResult_Z = z;
}

int GetRadian2D(int, int, int, int)
{
	return 0;
}

smCHAR* CheckOtherPlayPosi(int, int, int)
{
	return nullptr;
}

smRENDER3D::smRENDER3D()
{
}

smRENDER3D::~smRENDER3D()
{
}

int smRENDER3D::SetCameraPosi(int, int, int, int, int, int)
{
	return TRUE;
}

int smRENDER3D::SetCameraPosi(int, int, int, smEMATRIX*)
{
	return TRUE;
}

int smRENDER3D::InitStageMesh(smSTAGE_VERTEX*, DWORD)
{
	return TRUE;
}

int smRENDER3D::Init()
{
	return TRUE;
}

int smRENDER3D::SetClipStates(DWORD)
{
	return TRUE;
}

int smRENDER3D::SetMaterialGroup(smMATERIAL_GROUP*)
{
	return TRUE;
}

smRENDFACE* smRENDER3D::AddStageFace(smSTAGE_FACE*)
{
	return nullptr;
}

smRENDVERTEX* smRENDER3D::AddObjectVertex(smVERTEX*, DWORD)
{
	return nullptr;
}

smRENDFACE* smRENDER3D::AddObjectFace(smFACE*)
{
	return nullptr;
}

int smRENDER3D::ClipRendFace()
{
	return 0;
}

int smRENDER3D::GeomVertex2D(int)
{
	return 0;
}

int smRENDER3D::RenderD3D(int)
{
	return 0;
}

int smRENDER3D::RenderD3D()
{
	return 0;
}

smSTAGE_OBJECT::smSTAGE_OBJECT()
{
	ZeroMemory(ObjectMap, sizeof(ObjectMap));
	ZeroMemory(mObj, sizeof(mObj));
	nObj = 0;
	SumCnt = 0;
	ZeroMemory(&Camera, sizeof(Camera));
	ZeroMemory(&CameraAngle, sizeof(CameraAngle));
}

smSTAGE_OBJECT::~smSTAGE_OBJECT()
{
}

int smSTAGE_OBJECT::Draw(int, int, int, int, int, int)
{
	return 0;
}

int smSTAGE_OBJECT::DrawOpening(int, int, int, int, int, int, int)
{
	return 0;
}
