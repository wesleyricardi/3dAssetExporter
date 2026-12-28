#include "TextureLoader.h"

#include "ImageDecoder.h"
#include "PathResolver.h"

#include <algorithm>
#include <cstring>
#include <cctype>

namespace AssetExporter
{
	namespace
	{
		bool HasTransparency(const std::vector<unsigned char>& rgba)
		{
			for (std::size_t i = 3; i < rgba.size(); i += 4)
			{
				if (rgba[i] != 255)
					return true;
			}
			return false;
		}

		void ApplyOpacityMap(LoadedTexture& texture, const std::filesystem::path& path)
		{
			std::vector<unsigned char> mask;
			int width = 0, height = 0, components = 0;
			if (!DecodeLegacyImage(path, mask, width, height, components))
				return;

			// Both maps share UVs. Sample the mask at each base texel's center.
			for (int y = 0; y < texture.Height; ++y)
			{
				const int my = static_cast<int>((y + 0.5) * height / texture.Height);
				for (int x = 0; x < texture.Width; ++x)
				{
					const int mx = static_cast<int>((x + 0.5) * width / texture.Width);
					const auto* rgb = &mask[(static_cast<std::size_t>(my) * width + mx) * 4];
					texture.Pixels[(static_cast<std::size_t>(y) * texture.Width + x) * 4 + 3] =
						static_cast<unsigned char>((2126 * rgb[0] + 7152 * rgb[1] + 722 * rgb[2] + 5000) / 10000);
				}
			}
		}

		int LoadTexture(const std::filesystem::path& basePath, const std::filesystem::path& maskPath, LoadedScene& scene)
		{
			const std::string base = basePath.string();
			const std::string mask = maskPath.string();
			for (std::size_t i = 0; i < scene.Textures.size(); ++i)
			{
				const auto& previous = scene.Textures[i];
				if (_stricmp(previous.SourcePath.c_str(), base.c_str()) == 0 &&
					_stricmp(previous.OpacityPath.c_str(), mask.c_str()) == 0)
					return static_cast<int>(i);
			}

			LoadedTexture texture;
			texture.SourcePath = base;
			texture.OpacityPath = mask;
			texture.MimeType = "image/png";
			texture.Name = basePath.filename().string();
			// External .gltf images must also be unique for different masks on the same base.
			const auto nameTaken = [&](const LoadedTexture& other) {
				return _stricmp(other.Name.c_str(), texture.Name.c_str()) == 0;
			};
			for (int suffix = 2; std::any_of(scene.Textures.begin(), scene.Textures.end(), nameTaken); ++suffix)
				texture.Name = basePath.filename().string() + "_" + std::to_string(suffix);

			auto& pixels = texture.Pixels;
			if (!DecodeLegacyImage(basePath, pixels, texture.Width, texture.Height, texture.Components))
				return -1;

			// Legacy 32-bit BMPs can contain arbitrary padding in the fourth byte.
			// Only a separately supplied opacity map can give these BMPs alpha.
			if (_stricmp(basePath.extension().string().c_str(), ".bmp") == 0)
			{
				for (std::size_t i = 3; i < pixels.size(); i += 4)
					pixels[i] = 255;
			}
			if (!maskPath.empty())
				ApplyOpacityMap(texture, maskPath);

			// Keep 24-bit BMP/TGA opaque even in importers that infer blending from RGBA.
			if (!HasTransparency(pixels))
			{
				std::size_t dst = 0;
				for (std::size_t src = 0; src < pixels.size(); src += 4)
				{
					pixels[dst++] = pixels[src];
					pixels[dst++] = pixels[src + 1];
					pixels[dst++] = pixels[src + 2];
				}
				pixels.resize(dst);
				texture.Components = 3;
			}

			scene.Textures.push_back(std::move(texture));
			return static_cast<int>(scene.Textures.size() - 1);
		}
	}

	const LegacyTexLink* ResolveTexLink(const std::vector<LegacyTexLink>& links,
		std::uint32_t base, std::uint32_t address)
	{
		if (!address || address < base) return nullptr;
		const auto offset = address - base;
		const auto index = offset / sizeof(LegacyTexLink);
		if (offset % sizeof(LegacyTexLink) != 0 || index >= links.size()) return nullptr;
		return &links[index];
	}

	LoadedMaterial LoadSurfaceMaterial(
		const std::filesystem::path& inputPath, const ParsedMaterial& source,
		std::size_t index, LoadedScene& scene, const LegacyAssetLoadOptions& options, bool stage)
	{
		LoadedMaterial material;
		material.Name = "material_" + std::to_string(index);
		material.DoubleSided = source.Header.TwoSide != 0;
		const bool hasBase = !source.TextureNames.empty() && !source.TextureNames.front().empty();
		if (hasBase)
			material.Name = std::filesystem::path(source.TextureNames.front()).stem().string();

		if (options.UseDiagnosticSolidTexture || options.UseDiagnosticCheckerTexture)
		{
			material.BaseColorTextureIndex = options.UseDiagnosticSolidTexture
				? EnsureDiagnosticSolidTexture(scene) : EnsureDiagnosticCheckerTexture(scene);
			return material;
		}
		// Standard alpha blending multiplies texture alpha by material opacity.
		// Keep this on the material: one bitmap can serve several opacities.
		if (source.Header.BlendType == 1 && source.Header.Transparency > 0.0f)
		{
			material.Opacity = 1.0f - std::min(1.0f, source.Header.Transparency);
			material.AlphaBlend = true;
		}
		if (!hasBase)
			return material;

		const auto base = ResolveLegacyPath(inputPath, source.TextureNames.front());
		if (base.empty())
			return material;

		std::filesystem::path mask;
		if (!source.TextureAlphaNames.empty() && !source.TextureAlphaNames.front().empty())
			mask = ResolveLegacyPath(inputPath, source.TextureAlphaNames.front());

		// A repeated path means use the original alpha, never the image's red channel.
		const bool explicitMask = source.Header.MapOpacity != 0 || !mask.empty();
		if (!mask.empty() && _wcsicmp(base.lexically_normal().c_str(), mask.lexically_normal().c_str()) == 0)
			mask.clear();

		const int textureIndex = LoadTexture(base, mask, scene);
		material.BaseColorTextureIndex = textureIndex;

		if (stage && !options.IgnoreTexLink && textureIndex >= 0)
		{
			for (int i = 0; i < 2 && i < static_cast<int>(source.TextureNames.size()); ++i)
			{
				material.Form[i] = source.Header.TextureFormState[i];
				material.Operation[i] = source.Header.TextureStageState[i];
			}
			if (source.TextureNames.size() > 1 && (material.Form[0] || material.Form[1]) &&
				std::filesystem::path(source.TextureNames[1]).has_extension())
			{
				const auto layer = ResolveLegacyPath(inputPath, source.TextureNames[1]);
				if (std::filesystem::is_regular_file(layer))
					material.LayerTextureIndex = LoadTexture(layer, {}, scene);
			}
		}

		// Static multiplicative lightmaps use their own UVs. Ordinary duplicate
		// diffuse slots (e.g. Cc008) must not darken the model a second time.
		const auto op = source.Header.TextureStageState[1];
		if (!options.IgnoreTexLink && textureIndex >= 0 && source.TextureNames.size() > 1 &&
			(op == 0 || op == 4) && source.Header.TextureFormState[1] == 0)
		{
			const auto layer = ResolveLegacyPath(inputPath, source.TextureNames[1]);
			auto stem = layer.stem().string();
			std::transform(stem.begin(), stem.end(), stem.begin(),
				[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			if ((stem.find("lightingmap") != std::string::npos || stem.find("lightmap") != std::string::npos) &&
				_wcsicmp(base.lexically_normal().c_str(), layer.lexically_normal().c_str()) != 0)
				material.LightmapTextureIndex = LoadTexture(layer, {}, scene);
		}
		if (textureIndex >= 0 && scene.Textures[textureIndex].Components == 4)
		{
			material.AlphaMask = explicitMask && material.Opacity == 1.0f;
			material.AlphaCutoff = 60.0f / 255.0f;
			// BLEND_ALPHA is the legacy default even on solid surfaces. Additive
			// and color-based blend modes have no direct glTF equivalent.
			material.AlphaBlend = !material.AlphaMask && source.Header.BlendType == 1;
		}
		return material;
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
