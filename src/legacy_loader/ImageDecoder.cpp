#include "ImageDecoder.h"

#include <stb_image.h>

#include <algorithm>
#include <fstream>

namespace AssetExporter
{
	bool UnlockLegacyImage(std::vector<unsigned char>& bytes, const std::filesystem::path& path)
	{
		std::string extension = path.extension().string();
		std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

		if (extension == ".bmp")
		{
			if (bytes.size() < 14)
			{
				return false;
			}

			if (bytes[0] != 'B' || bytes[1] != 'M')
			{
				bytes[0] = 'B';
				bytes[1] = 'M';
				for (unsigned char c = 2; c < 14; ++c)
				{
					bytes[c] = static_cast<unsigned char>(bytes[c] - (c * c));
				}
			}

			bytes[2] = 0;
			bytes[3] = 0;
			bytes[4] = 0;
			bytes[5] = 0;
			return true;
		}

		if (extension == ".tga")
		{
			if (bytes.size() < 18)
			{
				return false;
			}

			if (bytes[0] == 'G' && bytes[1] == '8')
			{
				bytes[0] = 0;
				bytes[1] = 0;
				for (unsigned char c = 2; c < 18; ++c)
				{
					bytes[c] = static_cast<unsigned char>(bytes[c] - (c * c));
				}
			}

			return true;
		}

		if (extension == ".png")
		{
			if (bytes.size() > 0x0F && bytes[0x0F] == 0x53)
			{
				bytes[0x0F] = 0x52;
			}
		}

		return true;
	}

	bool DecodeLegacyImage(
		const std::filesystem::path& imagePath,
		std::vector<unsigned char>& pixels,
		int& width,
		int& height,
		int& components)
	{
		std::ifstream file(imagePath, std::ios::binary);
		if (!file.is_open())
		{
			return false;
		}

		std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
		if (bytes.empty() || !UnlockLegacyImage(bytes, imagePath))
		{
			return false;
		}

		unsigned char* decoded = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &width, &height, &components, 4);
		if (!decoded)
		{
			return false;
		}

		components = 4;
		pixels.assign(decoded, decoded + (width * height * 4));
		stbi_image_free(decoded);
		return true;
	}
}
