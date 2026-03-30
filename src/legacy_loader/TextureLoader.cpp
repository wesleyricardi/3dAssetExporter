#include "TextureLoader.h"

#include "ImageDecoder.h"
#include "PathResolver.h"

#include <algorithm>
#include <cstring>

namespace AssetExporter
{
	bool LoadTexture(const std::filesystem::path& inputPath, const ParsedMaterial& material, LoadedScene& scene)
	{
		if (material.TextureNames.empty() || material.TextureNames.front().empty())
		{
			return false;
		}

		const std::filesystem::path texturePath = ResolveLegacyPath(inputPath, material.TextureNames.front());
		if (texturePath.empty())
		{
			return false;
		}

		for (std::size_t index = 0; index < scene.Textures.size(); ++index)
		{
			if (_stricmp(scene.Textures[index].SourcePath.c_str(), texturePath.string().c_str()) == 0)
			{
				return true;
			}
		}

		std::vector<unsigned char> basePixels;
		int width = 0;
		int height = 0;
		int components = 0;
		if (!DecodeLegacyImage(texturePath, basePixels, width, height, components))
		{
			return false;
		}

		std::filesystem::path alphaPath;
		if (!material.TextureAlphaNames.empty() && !material.TextureAlphaNames.front().empty())
		{
			alphaPath = ResolveLegacyPath(inputPath, material.TextureAlphaNames.front());
		}

		std::string baseExtension = texturePath.extension().string();
		std::transform(baseExtension.begin(), baseExtension.end(), baseExtension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		const bool baseTextureHasOpacity = baseExtension == ".tga";

		if (!alphaPath.empty())
		{
			std::vector<unsigned char> alphaPixels;
			int alphaWidth = 0;
			int alphaHeight = 0;
			int alphaComponents = 0;
			if (DecodeLegacyImage(alphaPath, alphaPixels, alphaWidth, alphaHeight, alphaComponents) &&
				alphaWidth == width &&
				alphaHeight == height)
			{
				for (int pixelIndex = 0; pixelIndex < width * height; ++pixelIndex)
				{
					basePixels[static_cast<std::size_t>(pixelIndex) * 4 + 3] =
						alphaPixels[static_cast<std::size_t>(pixelIndex) * 4 + 0];
				}
			}
		}
		else if (!baseTextureHasOpacity)
		{
			for (int pixelIndex = 0; pixelIndex < width * height; ++pixelIndex)
			{
				basePixels[static_cast<std::size_t>(pixelIndex) * 4 + 3] = 255;
			}
		}

		LoadedTexture texture;
		texture.Name = texturePath.filename().string();
		texture.SourcePath = texturePath.string();
		texture.MimeType = "image/png";
		texture.Width = width;
		texture.Height = height;
		texture.Components = 4;
		texture.Pixels = std::move(basePixels);

		scene.Textures.push_back(std::move(texture));
		return true;
	}

	int FindTextureIndex(const LoadedScene& scene, const std::filesystem::path& resolvedPath)
	{
		for (std::size_t index = 0; index < scene.Textures.size(); ++index)
		{
			if (_stricmp(scene.Textures[index].SourcePath.c_str(), resolvedPath.string().c_str()) == 0)
			{
				return static_cast<int>(index);
			}
		}

		return -1;
	}

	int EnsureDiagnosticCheckerTexture(LoadedScene& scene)
	{
		for (std::size_t index = 0; index < scene.Textures.size(); ++index)
		{
			if (scene.Textures[index].Name == "__diagnostic_checker__")
			{
				return static_cast<int>(index);
			}
		}

		LoadedTexture texture;
		texture.Name = "__diagnostic_checker__";
		texture.SourcePath = "__generated__";
		texture.MimeType = "image/png";
		texture.Width = 128;
		texture.Height = 128;
		texture.Components = 4;
		texture.Pixels.resize(static_cast<std::size_t>(texture.Width * texture.Height * 4));

		for (int y = 0; y < texture.Height; ++y)
		{
			for (int x = 0; x < texture.Width; ++x)
			{
				const bool dark = (((x / 16) + (y / 16)) & 1) == 0;
				const unsigned char r = dark ? 35 : 230;
				const unsigned char g = dark ? 180 : 35;
				const unsigned char b = dark ? 230 : 35;
				const std::size_t offset = static_cast<std::size_t>((y * texture.Width + x) * 4);
				texture.Pixels[offset + 0] = r;
				texture.Pixels[offset + 1] = g;
				texture.Pixels[offset + 2] = b;
				texture.Pixels[offset + 3] = 255;
			}
		}

		scene.Textures.push_back(std::move(texture));
		return static_cast<int>(scene.Textures.size() - 1);
	}

	int EnsureDiagnosticSolidTexture(LoadedScene& scene)
	{
		for (std::size_t index = 0; index < scene.Textures.size(); ++index)
		{
			if (scene.Textures[index].Name == "__diagnostic_solid__")
			{
				return static_cast<int>(index);
			}
		}

		LoadedTexture texture;
		texture.Name = "__diagnostic_solid__";
		texture.SourcePath = "__generated__";
		texture.MimeType = "image/png";
		texture.Width = 1;
		texture.Height = 1;
		texture.Components = 4;
		texture.Pixels = { 255, 255, 255, 255 };

		scene.Textures.push_back(std::move(texture));
		return static_cast<int>(scene.Textures.size() - 1);
	}
}
