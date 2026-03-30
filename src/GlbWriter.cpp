#include "GlbWriter.h"

#include "Pch.h"
#include <gdiplus.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace AssetExporter
{
	namespace
	{
		BOOL LocalDecryptBMP(char* pBuffer, unsigned int uBufferSize)
		{
			if (uBufferSize < 14)
				return FALSE;

			if ((pBuffer[0] != 'B') || (pBuffer[1] != 'M'))
			{
				pBuffer[0] = 'B';
				pBuffer[1] = 'M';

				for (unsigned char c = 2; c < 14; c++)
					pBuffer[c] -= (c * c);
			}

			pBuffer[2] = 0;
			pBuffer[3] = 0;
			pBuffer[4] = 0;
			pBuffer[5] = 0;

			return TRUE;
		}

		BOOL LocalDecryptTGA(char* pBuffer, unsigned int uBufferSize)
		{
			if (uBufferSize < 18)
				return FALSE;

			if ((pBuffer[0] == 'G') && (pBuffer[1] == '8'))
			{
				pBuffer[0] = 0;
				pBuffer[1] = 0;

				for (unsigned char c = 2; c < 18; c++)
					pBuffer[c] -= (c * c);
			}

			return TRUE;
		}

		struct ScopedCom
		{
			HRESULT Result = E_FAIL;
			bool Active = false;

			ScopedCom()
			{
				Result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
				Active = SUCCEEDED(Result);
			}

			~ScopedCom()
			{
				if (Active)
					CoUninitialize();
			}
		};

		struct ScopedGdiPlus
		{
			ULONG_PTR Token = 0;
			bool Active = false;

			ScopedGdiPlus()
			{
				Gdiplus::GdiplusStartupInput input;
				Active = Gdiplus::GdiplusStartup(&Token, &input, nullptr) == Gdiplus::Ok;
			}

			~ScopedGdiPlus()
			{
				if (Active)
					Gdiplus::GdiplusShutdown(Token);
			}
		};

		constexpr std::uint32_t GlbMagic = 0x46546C67;
		constexpr std::uint32_t GlbVersion = 2;
		constexpr std::uint32_t JsonChunkType = 0x4E4F534A;
		constexpr std::uint32_t BinChunkType = 0x004E4942;

		struct AccessorIds
		{
			int Indices = -1;
			int Positions = -1;
			int Normals = -1;
			int TexCoords = -1;
		};

		struct BufferViewDef
		{
			std::uint32_t Offset = 0;
			std::uint32_t Length = 0;
			std::uint32_t Target = 0;
		};

		struct AccessorDef
		{
			int BufferView = -1;
			std::uint32_t ComponentType = 0;
			std::uint32_t Count = 0;
			std::string Type;
			std::vector<float> Min;
			std::vector<float> Max;
		};

		struct ImageDef
		{
			int BufferView = -1;
			std::string MimeType;
			std::string Name;
		};

		struct DecodedImage
		{
			std::uint32_t Width = 0;
			std::uint32_t Height = 0;
			std::vector<std::uint8_t> Pixels;
		};

		template <typename T>
		struct ComReleaser
		{
			void operator()(T* value) const
			{
				if (value)
					value->Release();
			}
		};

		template <typename T>
		using ComPtr = std::unique_ptr<T, ComReleaser<T>>;

		void Align4(std::vector<std::uint8_t>& buffer)
		{
			while ((buffer.size() % 4) != 0)
				buffer.push_back(0);
		}

		void AppendRaw(std::vector<std::uint8_t>& buffer, const void* data, std::size_t length)
		{
			const auto* bytes = static_cast<const std::uint8_t*>(data);
			buffer.insert(buffer.end(), bytes, bytes + length);
		}

		template <typename T>
		void AppendSpan(std::vector<std::uint8_t>& buffer, const std::vector<T>& values)
		{
			if (!values.empty())
				AppendRaw(buffer, values.data(), sizeof(T) * values.size());
		}

		void WriteUInt32(std::ofstream& stream, std::uint32_t value)
		{
			stream.write(reinterpret_cast<const char*>(&value), sizeof(value));
		}

		bool ReadFileBytes(const std::filesystem::path& path, std::vector<std::uint8_t>& bytes)
		{
			std::ifstream stream(path, std::ios::binary);
			if (!stream)
				return false;

			stream.seekg(0, std::ios::end);
			const auto size = stream.tellg();
			stream.seekg(0, std::ios::beg);
			if (size <= 0)
				return false;

			bytes.resize(static_cast<std::size_t>(size));
			stream.read(reinterpret_cast<char*>(bytes.data()), size);
			return static_cast<bool>(stream);
		}

		void UnlockLegacyTexture(std::vector<std::uint8_t>& bytes, const std::string& extension)
		{
			if (_stricmp(extension.c_str(), "bmp") == 0)
			{
				LocalDecryptBMP(reinterpret_cast<char*>(bytes.data()), static_cast<unsigned int>(bytes.size()));
			}
			else if (_stricmp(extension.c_str(), "tga") == 0)
			{
				LocalDecryptTGA(reinterpret_cast<char*>(bytes.data()), static_cast<unsigned int>(bytes.size()));
			}
			else if (_stricmp(extension.c_str(), "png") == 0)
			{
				if (bytes.size() > 0x0F && bytes[0x0F] == 0x53)
					bytes[0x0F] = 0x52;
			}
		}

		int FindPngEncoderClsid(CLSID& clsid)
		{
			UINT count = 0;
			UINT size = 0;
			if (Gdiplus::GetImageEncodersSize(&count, &size) != Gdiplus::Ok || size == 0)
				return -1;

			std::vector<std::uint8_t> buffer(size);
			auto* encoders = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buffer.data());
			if (Gdiplus::GetImageEncoders(count, size, encoders) != Gdiplus::Ok)
				return -1;

			for (UINT i = 0; i < count; ++i)
			{
				if (wcscmp(encoders[i].MimeType, L"image/png") == 0)
				{
					clsid = encoders[i].Clsid;
					return static_cast<int>(i);
				}
			}

			return -1;
		}

		bool DecodeWithGdiPlus(const std::vector<std::uint8_t>& inputBytes, DecodedImage& image)
		{
			HGLOBAL global = GlobalAlloc(GMEM_MOVEABLE, inputBytes.size());
			if (!global)
				return false;

			void* memory = GlobalLock(global);
			if (!memory)
			{
				GlobalFree(global);
				return false;
			}

			memcpy(memory, inputBytes.data(), inputBytes.size());
			GlobalUnlock(global);

			IStream* rawStream = nullptr;
			if (FAILED(CreateStreamOnHGlobal(global, TRUE, &rawStream)))
			{
				GlobalFree(global);
				return false;
			}
			ComPtr<IStream> stream(rawStream);

			std::unique_ptr<Gdiplus::Bitmap> bitmap(Gdiplus::Bitmap::FromStream(stream.get(), FALSE));
			if (!bitmap || bitmap->GetLastStatus() != Gdiplus::Ok)
				return false;

			image.Width = bitmap->GetWidth();
			image.Height = bitmap->GetHeight();
			image.Pixels.resize(static_cast<std::size_t>(image.Width) * image.Height * 4);

			Gdiplus::Rect rect(0, 0, static_cast<INT>(image.Width), static_cast<INT>(image.Height));
			Gdiplus::BitmapData bitmapData = {};
			if (bitmap->LockBits(&rect, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bitmapData) != Gdiplus::Ok)
				return false;

			for (std::uint32_t y = 0; y < image.Height; ++y)
			{
				const auto* source = static_cast<const std::uint8_t*>(bitmapData.Scan0) + (bitmapData.Stride * y);
				auto* target = image.Pixels.data() + (static_cast<std::size_t>(image.Width) * 4 * y);
				memcpy(target, source, static_cast<std::size_t>(image.Width) * 4);
			}

			bitmap->UnlockBits(&bitmapData);
			return true;
		}

		bool DecodeTga(const std::vector<std::uint8_t>& inputBytes, DecodedImage& image)
		{
			if (inputBytes.size() < 18)
				return false;

			const std::uint8_t idLength = inputBytes[0];
			const std::uint8_t imageType = inputBytes[2];
			const std::uint16_t width = static_cast<std::uint16_t>(inputBytes[12] | (inputBytes[13] << 8));
			const std::uint16_t height = static_cast<std::uint16_t>(inputBytes[14] | (inputBytes[15] << 8));
			const std::uint8_t pixelDepth = inputBytes[16];
			const std::uint8_t imageDescriptor = inputBytes[17];

			if (width == 0 || height == 0)
				return false;
			if (pixelDepth != 24 && pixelDepth != 32)
				return false;
			if (imageType != 2 && imageType != 10)
				return false;

			const std::size_t bytesPerPixel = pixelDepth / 8;
			std::size_t offset = 18 + idLength;
			image.Width = width;
			image.Height = height;
			image.Pixels.assign(static_cast<std::size_t>(width) * height * 4, 0);

			auto writePixel = [&](std::size_t pixelIndex, const std::uint8_t* source)
			{
				image.Pixels[pixelIndex * 4 + 0] = source[0];
				image.Pixels[pixelIndex * 4 + 1] = source[1];
				image.Pixels[pixelIndex * 4 + 2] = source[2];
				image.Pixels[pixelIndex * 4 + 3] = bytesPerPixel == 4 ? source[3] : 255;
			};

			const bool topOrigin = (imageDescriptor & 0x20) != 0;
			const std::size_t pixelCount = static_cast<std::size_t>(width) * height;
			std::size_t pixelIndex = 0;

			while (pixelIndex < pixelCount)
			{
				if (offset >= inputBytes.size())
					return false;

				if (imageType == 10)
				{
					const std::uint8_t packet = inputBytes[offset++];
					const std::size_t runLength = (packet & 0x7F) + 1;
					if (packet & 0x80)
					{
						if (offset + bytesPerPixel > inputBytes.size())
							return false;
						for (std::size_t i = 0; i < runLength && pixelIndex < pixelCount; ++i, ++pixelIndex)
						{
							const std::size_t y = pixelIndex / width;
							const std::size_t x = pixelIndex % width;
							const std::size_t targetY = topOrigin ? y : (height - 1 - y);
							writePixel(targetY * width + x, &inputBytes[offset]);
						}
						offset += bytesPerPixel;
					}
					else
					{
						for (std::size_t i = 0; i < runLength && pixelIndex < pixelCount; ++i, ++pixelIndex)
						{
							if (offset + bytesPerPixel > inputBytes.size())
								return false;
							const std::size_t y = pixelIndex / width;
							const std::size_t x = pixelIndex % width;
							const std::size_t targetY = topOrigin ? y : (height - 1 - y);
							writePixel(targetY * width + x, &inputBytes[offset]);
							offset += bytesPerPixel;
						}
					}
				}
				else
				{
					if (offset + bytesPerPixel > inputBytes.size())
						return false;
					const std::size_t y = pixelIndex / width;
					const std::size_t x = pixelIndex % width;
					const std::size_t targetY = topOrigin ? y : (height - 1 - y);
					writePixel(targetY * width + x, &inputBytes[offset]);
					offset += bytesPerPixel;
					++pixelIndex;
				}
			}

			return true;
		}

		bool EncodePngWithGdiPlus(const DecodedImage& image, std::vector<std::uint8_t>& pngBytes)
		{
			CLSID encoderClsid = {};
			if (FindPngEncoderClsid(encoderClsid) < 0)
				return false;

			std::vector<std::uint8_t> writablePixels = image.Pixels;
			std::unique_ptr<Gdiplus::Bitmap> bitmap(new Gdiplus::Bitmap(
				static_cast<INT>(image.Width),
				static_cast<INT>(image.Height),
				static_cast<INT>(image.Width * 4),
				PixelFormat32bppARGB,
				reinterpret_cast<BYTE*>(writablePixels.data())));

			if (!bitmap || bitmap->GetLastStatus() != Gdiplus::Ok)
				return false;

			IStream* rawStream = nullptr;
			if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &rawStream)))
				return false;
			ComPtr<IStream> stream(rawStream);

			if (bitmap->Save(stream.get(), &encoderClsid, nullptr) != Gdiplus::Ok)
				return false;

			HGLOBAL global = nullptr;
			if (FAILED(GetHGlobalFromStream(stream.get(), &global)))
				return false;

			const SIZE_T size = GlobalSize(global);
			void* memory = GlobalLock(global);
			if (!memory || size == 0)
			{
				if (memory)
					GlobalUnlock(global);
				return false;
			}

			pngBytes.assign(static_cast<const std::uint8_t*>(memory),
			                static_cast<const std::uint8_t*>(memory) + size);
			GlobalUnlock(global);
			return true;
		}

		bool LoadTextureAsPngBytes(const ExportScene& scene, const ExportTexture& texture,
		                           std::vector<std::uint8_t>& pngBytes, std::string& error)
		{
			std::filesystem::path texturePath = texture.SourcePath;
			if (texturePath.is_relative())
				texturePath = std::filesystem::path(scene.SourceDirectory) / texturePath;

			std::vector<std::uint8_t> fileBytes;
			if (!ReadFileBytes(texturePath, fileBytes))
			{
				error = "Could not read texture file: " + texturePath.string();
				return false;
			}

			const std::string extension = texturePath.extension().string();
			const std::string cleanExtension = extension.size() > 1 ? extension.substr(1) : extension;
			UnlockLegacyTexture(fileBytes, cleanExtension);

			if (_stricmp(cleanExtension.c_str(), "png") == 0)
			{
				pngBytes = std::move(fileBytes);
				return true;
			}

			DecodedImage decodedImage;
			bool decoded = false;
			if (_stricmp(cleanExtension.c_str(), "bmp") == 0)
				decoded = DecodeWithGdiPlus(fileBytes, decodedImage);
			else if (_stricmp(cleanExtension.c_str(), "tga") == 0)
				decoded = DecodeTga(fileBytes, decodedImage);

			if (!decoded)
			{
				error = "Unsupported or unreadable texture format for GLB conversion: " + texturePath.string();
				return false;
			}

			if (!EncodePngWithGdiPlus(decodedImage, pngBytes))
			{
				error = "Could not encode PNG texture for: " + texturePath.string();
				return false;
			}

			return true;
		}

		AccessorIds AppendPrimitive(const ExportPrimitive& primitive,
		                            std::vector<std::uint8_t>& binBuffer,
		                            std::vector<BufferViewDef>& bufferViews,
		                            std::vector<AccessorDef>& accessors)
		{
			AccessorIds ids;

			Align4(binBuffer);
			const std::uint32_t indexOffset = static_cast<std::uint32_t>(binBuffer.size());
			AppendSpan(binBuffer, primitive.Indices);
			bufferViews.push_back({indexOffset, static_cast<std::uint32_t>(primitive.Indices.size() * sizeof(std::uint32_t)), 34963});
			ids.Indices = static_cast<int>(accessors.size());
			accessors.push_back({static_cast<int>(bufferViews.size() - 1), 5125, static_cast<std::uint32_t>(primitive.Indices.size()), "SCALAR", {}, {}});

			Align4(binBuffer);
			const std::uint32_t positionOffset = static_cast<std::uint32_t>(binBuffer.size());
			AppendSpan(binBuffer, primitive.Positions);
			bufferViews.push_back({positionOffset, static_cast<std::uint32_t>(primitive.Positions.size() * sizeof(Float3)), 34962});

			std::array<float, 3> minValues = {
				std::numeric_limits<float>::max(),
				std::numeric_limits<float>::max(),
				std::numeric_limits<float>::max()
			};
			std::array<float, 3> maxValues = {
				std::numeric_limits<float>::lowest(),
				std::numeric_limits<float>::lowest(),
				std::numeric_limits<float>::lowest()
			};

			for (const Float3& position : primitive.Positions)
			{
				minValues[0] = std::min(minValues[0], position.X);
				minValues[1] = std::min(minValues[1], position.Y);
				minValues[2] = std::min(minValues[2], position.Z);
				maxValues[0] = std::max(maxValues[0], position.X);
				maxValues[1] = std::max(maxValues[1], position.Y);
				maxValues[2] = std::max(maxValues[2], position.Z);
			}

			ids.Positions = static_cast<int>(accessors.size());
			accessors.push_back({
				static_cast<int>(bufferViews.size() - 1),
				5126,
				static_cast<std::uint32_t>(primitive.Positions.size()),
				"VEC3",
				{minValues[0], minValues[1], minValues[2]},
				{maxValues[0], maxValues[1], maxValues[2]}
			});

			if (!primitive.Normals.empty())
			{
				Align4(binBuffer);
				const std::uint32_t normalOffset = static_cast<std::uint32_t>(binBuffer.size());
				AppendSpan(binBuffer, primitive.Normals);
				bufferViews.push_back({normalOffset, static_cast<std::uint32_t>(primitive.Normals.size() * sizeof(Float3)), 34962});
				ids.Normals = static_cast<int>(accessors.size());
				accessors.push_back({static_cast<int>(bufferViews.size() - 1), 5126, static_cast<std::uint32_t>(primitive.Normals.size()), "VEC3", {}, {}});
			}

			if (!primitive.TexCoords.empty())
			{
				Align4(binBuffer);
				const std::uint32_t texCoordOffset = static_cast<std::uint32_t>(binBuffer.size());
				AppendSpan(binBuffer, primitive.TexCoords);
				bufferViews.push_back({texCoordOffset, static_cast<std::uint32_t>(primitive.TexCoords.size() * sizeof(Float2)), 34962});
				ids.TexCoords = static_cast<int>(accessors.size());
				accessors.push_back({static_cast<int>(bufferViews.size() - 1), 5126, static_cast<std::uint32_t>(primitive.TexCoords.size()), "VEC2", {}, {}});
			}

			return ids;
		}

		std::string BuildJson(const ExportScene& scene,
		                      std::uint32_t bufferLength,
		                      const std::vector<BufferViewDef>& bufferViews,
		                      const std::vector<AccessorDef>& accessors,
		                      const std::vector<AccessorIds>& meshAccessors,
		                      const std::vector<ImageDef>& images,
		                      const std::vector<int>& imageJsonIndices,
		                      const std::vector<int>& textureJsonIndices)
		{
			std::ostringstream json;
			json << "{";
			json << "\"asset\":{\"version\":\"2.0\",\"generator\":\"AssetExporter v0\"},";
			json << "\"scene\":0,";
			json << "\"scenes\":[{\"nodes\":[";

			bool firstRoot = true;
			for (int nodeIndex = 0; nodeIndex < static_cast<int>(scene.Nodes.size()); ++nodeIndex)
			{
				if (scene.Nodes[nodeIndex].ParentIndex != -1)
					continue;

				if (!firstRoot)
					json << ",";
				firstRoot = false;
				json << nodeIndex;
			}
			json << "]}],";

			json << "\"nodes\":[";
			for (int i = 0; i < static_cast<int>(scene.Nodes.size()); ++i)
			{
				if (i > 0)
					json << ",";

				const ExportNode& node = scene.Nodes[i];
				json << "{";
				json << "\"name\":\"" << node.Name << "\"";
				if (node.MeshIndex >= 0)
					json << ",\"mesh\":" << node.MeshIndex;

				bool hasChildren = false;
				for (const ExportNode& candidate : scene.Nodes)
				{
					if (candidate.ParentIndex == i)
					{
						hasChildren = true;
						break;
					}
				}

				if (hasChildren)
				{
					json << ",\"children\":[";
					bool firstChild = true;
					for (int childIndex = 0; childIndex < static_cast<int>(scene.Nodes.size()); ++childIndex)
					{
						if (scene.Nodes[childIndex].ParentIndex != i)
							continue;

						if (!firstChild)
							json << ",";
						firstChild = false;
						json << childIndex;
					}
					json << "]";
				}

				json << "}";
			}
			json << "],";

			json << "\"meshes\":[";
			for (int meshIndex = 0; meshIndex < static_cast<int>(scene.Meshes.size()); ++meshIndex)
			{
				if (meshIndex > 0)
					json << ",";

				const ExportMesh& mesh = scene.Meshes[meshIndex];
				const AccessorIds& ids = meshAccessors[meshIndex];
				json << "{";
				json << "\"name\":\"" << mesh.Name << "\",";
				json << "\"primitives\":[{";
				json << "\"attributes\":{";
				json << "\"POSITION\":" << ids.Positions;
				if (ids.Normals >= 0)
					json << ",\"NORMAL\":" << ids.Normals;
				if (ids.TexCoords >= 0)
					json << ",\"TEXCOORD_0\":" << ids.TexCoords;
				json << "},";
				json << "\"indices\":" << ids.Indices;
				if (mesh.Primitive.MaterialIndex >= 0)
					json << ",\"material\":" << mesh.Primitive.MaterialIndex;
				json << "}]";
				json << "}";
			}
			json << "],";

			if (!scene.Materials.empty())
			{
				json << "\"images\":[";
				bool firstImage = true;
				for (int textureIndex = 0; textureIndex < static_cast<int>(images.size()); ++textureIndex)
				{
					const ImageDef& image = images[textureIndex];
					if (image.BufferView < 0)
						continue;
					if (!firstImage)
						json << ",";
					firstImage = false;
					json << "{";
					json << "\"bufferView\":" << image.BufferView << ",";
					json << "\"mimeType\":\"" << image.MimeType << "\"";
					if (!image.Name.empty())
						json << ",\"name\":\"" << image.Name << "\"";
					json << "}";
				}
				json << "],";

				json << "\"textures\":[";
				bool firstTexture = true;
				for (int textureIndex = 0; textureIndex < static_cast<int>(scene.Textures.size()); ++textureIndex)
				{
					if (textureIndex >= static_cast<int>(textureJsonIndices.size()) || textureJsonIndices[textureIndex] < 0)
						continue;
					if (!firstTexture)
						json << ",";
					firstTexture = false;
					json << "{\"source\":" << imageJsonIndices[textureIndex] << "}";
				}
				json << "],";

				json << "\"materials\":[";
				for (int materialIndex = 0; materialIndex < static_cast<int>(scene.Materials.size()); ++materialIndex)
				{
					if (materialIndex > 0)
						json << ",";

					const ExportMaterial& material = scene.Materials[materialIndex];
					json << "{";
					json << "\"name\":\"" << material.Name << "\"";
					if (material.BaseColorTextureIndex >= 0 &&
					    material.BaseColorTextureIndex < static_cast<int>(textureJsonIndices.size()) &&
					    textureJsonIndices[material.BaseColorTextureIndex] >= 0)
					{
						json << ",\"pbrMetallicRoughness\":{";
						json << "\"baseColorTexture\":{\"index\":" << textureJsonIndices[material.BaseColorTextureIndex] << "},";
						json << "\"metallicFactor\":0.0,";
						json << "\"roughnessFactor\":1.0";
						json << "}";
					}
					if (material.DoubleSided)
						json << ",\"doubleSided\":true";
					if (material.AlphaBlend)
						json << ",\"alphaMode\":\"BLEND\"";
					json << "}";
				}
				json << "],";
			}

			json << "\"buffers\":[{\"byteLength\":" << bufferLength << "}],";

			json << "\"bufferViews\":[";
			for (int i = 0; i < static_cast<int>(bufferViews.size()); ++i)
			{
				if (i > 0)
					json << ",";

				const BufferViewDef& view = bufferViews[i];
				json << "{";
				json << "\"buffer\":0,";
				json << "\"byteOffset\":" << view.Offset << ",";
				json << "\"byteLength\":" << view.Length;
				if (view.Target != 0)
					json << ",\"target\":" << view.Target;
				json << "}";
			}
			json << "],";

			json << "\"accessors\":[";
			for (int i = 0; i < static_cast<int>(accessors.size()); ++i)
			{
				if (i > 0)
					json << ",";

				const AccessorDef& accessor = accessors[i];
				json << "{";
				json << "\"bufferView\":" << accessor.BufferView << ",";
				json << "\"componentType\":" << accessor.ComponentType << ",";
				json << "\"count\":" << accessor.Count << ",";
				json << "\"type\":\"" << accessor.Type << "\"";

				if (!accessor.Min.empty())
				{
					json << ",\"min\":[";
					for (int valueIndex = 0; valueIndex < static_cast<int>(accessor.Min.size()); ++valueIndex)
					{
						if (valueIndex > 0)
							json << ",";
						json << accessor.Min[valueIndex];
					}
					json << "]";
				}

				if (!accessor.Max.empty())
				{
					json << ",\"max\":[";
					for (int valueIndex = 0; valueIndex < static_cast<int>(accessor.Max.size()); ++valueIndex)
					{
						if (valueIndex > 0)
							json << ",";
						json << accessor.Max[valueIndex];
					}
					json << "]";
				}

				json << "}";
			}
			json << "]";
			json << "}";

			return json.str();
		}
	}

	bool GlbWriter::Write(const ExportScene& scene, const std::filesystem::path& outputPath, std::string& error) const
	{
		if (scene.Meshes.empty())
		{
			error = "The scene does not have any meshes to export.";
			return false;
		}

		std::vector<std::uint8_t> binBuffer;
		std::vector<BufferViewDef> bufferViews;
		std::vector<AccessorDef> accessors;
		std::vector<AccessorIds> meshAccessors;
		std::vector<ImageDef> images(scene.Textures.size());
		std::vector<int> imageJsonIndices(scene.Textures.size(), -1);
		std::vector<int> textureJsonIndices(scene.Textures.size(), -1);
		meshAccessors.reserve(scene.Meshes.size());

		for (const ExportMesh& mesh : scene.Meshes)
			meshAccessors.push_back(AppendPrimitive(mesh.Primitive, binBuffer, bufferViews, accessors));

		ScopedCom com;
		ScopedGdiPlus gdiPlus;
		for (int textureIndex = 0; textureIndex < static_cast<int>(scene.Textures.size()); ++textureIndex)
		{
			std::vector<std::uint8_t> pngBytes;
			std::string textureError;
			if (!LoadTextureAsPngBytes(scene, scene.Textures[textureIndex], pngBytes, textureError))
				continue;

			Align4(binBuffer);
			const std::uint32_t imageOffset = static_cast<std::uint32_t>(binBuffer.size());
			AppendRaw(binBuffer, pngBytes.data(), pngBytes.size());
			bufferViews.push_back({imageOffset, static_cast<std::uint32_t>(pngBytes.size()), 0});
			images[textureIndex] = {static_cast<int>(bufferViews.size() - 1), "image/png", scene.Textures[textureIndex].Name};
			imageJsonIndices[textureIndex] = 0;
			textureJsonIndices[textureIndex] = 0;
		}

		int compactImageIndex = 0;
		int compactTextureIndex = 0;
		for (int textureIndex = 0; textureIndex < static_cast<int>(scene.Textures.size()); ++textureIndex)
		{
			if (images[textureIndex].BufferView < 0)
				continue;
			imageJsonIndices[textureIndex] = compactImageIndex++;
			textureJsonIndices[textureIndex] = compactTextureIndex++;
		}

		Align4(binBuffer);

		const std::string jsonBase = BuildJson(scene, static_cast<std::uint32_t>(binBuffer.size()), bufferViews, accessors, meshAccessors, images, imageJsonIndices, textureJsonIndices);
		std::string jsonChunk = jsonBase;
		while ((jsonChunk.size() % 4) != 0)
			jsonChunk.push_back(' ');

		const std::uint32_t totalLength = 12 +
			8 + static_cast<std::uint32_t>(jsonChunk.size()) +
			8 + static_cast<std::uint32_t>(binBuffer.size());

		const auto parentPath = outputPath.parent_path();
		if (!parentPath.empty())
			std::filesystem::create_directories(parentPath);

		std::ofstream stream(outputPath, std::ios::binary);
		if (!stream)
		{
			error = "Could not create output GLB file.";
			return false;
		}

		WriteUInt32(stream, GlbMagic);
		WriteUInt32(stream, GlbVersion);
		WriteUInt32(stream, totalLength);
		WriteUInt32(stream, static_cast<std::uint32_t>(jsonChunk.size()));
		WriteUInt32(stream, JsonChunkType);
		stream.write(jsonChunk.data(), static_cast<std::streamsize>(jsonChunk.size()));
		WriteUInt32(stream, static_cast<std::uint32_t>(binBuffer.size()));
		WriteUInt32(stream, BinChunkType);

		if (!binBuffer.empty())
			stream.write(reinterpret_cast<const char*>(binBuffer.data()), static_cast<std::streamsize>(binBuffer.size()));

		if (!stream)
		{
			error = "Failed while writing the GLB file.";
			return false;
		}

		return true;
	}
}
