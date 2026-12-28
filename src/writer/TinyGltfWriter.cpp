#include "TinyGltfWriter.h"

#include <tiny_gltf.h>
#include <json.hpp>
#include <stb_image_write.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <map>
#include <numeric>
#include <string>
#include <vector>

namespace AssetExporter
{
	namespace
	{
		// Legacy labels can contain stray bytes from fixed-width ANSI fields.
		// Sanitize only the display string, after all file and node lookups.
		std::string GltfName(const std::string& value)
		{
			if (std::all_of(value.begin(), value.end(), [](unsigned char c) { return c < 128; }))
				return value;
			using Json = nlohmann::json;
			const auto encoded = Json(value).dump(-1, ' ', false, Json::error_handler_t::replace);
			return Json::parse(encoded).get<std::string>();
		}

		template <typename T>
		void AppendRaw(std::vector<unsigned char>& buffer, const std::vector<T>& values)
		{
			if (values.empty())
			{
				return;
			}

			const std::size_t offset = buffer.size();
			buffer.resize(offset + (values.size() * sizeof(T)));
			std::memcpy(buffer.data() + offset, values.data(), values.size() * sizeof(T));
		}

		void Align4(std::vector<unsigned char>& buffer)
		{
			while ((buffer.size() % 4) != 0)
			{
				buffer.push_back(0);
			}
		}

		int CreateBufferView(
			tinygltf::Model& model,
			int target,
			const std::size_t byteOffset,
			const std::size_t byteLength)
		{
			tinygltf::BufferView view;
			view.buffer = 0;
			view.byteOffset = static_cast<int>(byteOffset);
			view.byteLength = static_cast<int>(byteLength);
			view.target = target;
			model.bufferViews.push_back(view);
			return static_cast<int>(model.bufferViews.size() - 1);
		}

		int CreateAccessor(
			tinygltf::Model& model,
			const int bufferView,
			const int componentType,
			const int count,
			const int type,
			const std::vector<double>& minValues,
			const std::vector<double>& maxValues)
		{
			tinygltf::Accessor accessor;
			accessor.bufferView = bufferView;
			accessor.byteOffset = 0;
			accessor.componentType = componentType;
			accessor.count = count;
			accessor.type = type;
			accessor.minValues = minValues;
			accessor.maxValues = maxValues;
			model.accessors.push_back(accessor);
			return static_cast<int>(model.accessors.size() - 1);
		}

		std::vector<double> ComputeMin3(const std::vector<float>& values)
		{
			std::vector<double> result(3, 0.0);
			if (values.size() < 3)
			{
				return result;
			}

			float minX = FLT_MAX;
			float minY = FLT_MAX;
			float minZ = FLT_MAX;
			for (std::size_t index = 0; index + 2 < values.size(); index += 3)
			{
				minX = std::min(minX, values[index + 0]);
				minY = std::min(minY, values[index + 1]);
				minZ = std::min(minZ, values[index + 2]);
			}

			result[0] = minX;
			result[1] = minY;
			result[2] = minZ;
			return result;
		}

		std::vector<double> ComputeMax3(const std::vector<float>& values)
		{
			std::vector<double> result(3, 0.0);
			if (values.size() < 3)
			{
				return result;
			}

			float maxX = -FLT_MAX;
			float maxY = -FLT_MAX;
			float maxZ = -FLT_MAX;
			for (std::size_t index = 0; index + 2 < values.size(); index += 3)
			{
				maxX = std::max(maxX, values[index + 0]);
				maxY = std::max(maxY, values[index + 1]);
				maxZ = std::max(maxZ, values[index + 2]);
			}

			result[0] = maxX;
			result[1] = maxY;
			result[2] = maxZ;
			return result;
		}

		std::vector<double> ComputeMin2(const std::vector<float>& values)
		{
			std::vector<double> result(2, 0.0);
			if (values.size() < 2)
			{
				return result;
			}

			float minX = FLT_MAX;
			float minY = FLT_MAX;
			for (std::size_t index = 0; index + 1 < values.size(); index += 2)
			{
				minX = std::min(minX, values[index + 0]);
				minY = std::min(minY, values[index + 1]);
			}

			result[0] = minX;
			result[1] = minY;
			return result;
		}

		std::vector<double> ComputeMax2(const std::vector<float>& values)
		{
			std::vector<double> result(2, 0.0);
			if (values.size() < 2)
			{
				return result;
			}

			float maxX = -FLT_MAX;
			float maxY = -FLT_MAX;
			for (std::size_t index = 0; index + 1 < values.size(); index += 2)
			{
				maxX = std::max(maxX, values[index + 0]);
				maxY = std::max(maxY, values[index + 1]);
			}

			result[0] = maxX;
			result[1] = maxY;
			return result;
		}

		// glTF core has no RGB lightmap slot. Keep the original texture and UV1
		// for engines, and provide a vertex-sampled preview for standard viewers.
		std::vector<float> LightmapColors(const LoadedTexture& map, const std::vector<float>& uv)
		{
			auto linear = [](unsigned char value)
			{
				const float s = value / 255.0f;
				return s <= 0.04045f ? s / 12.92f : std::pow((s + 0.055f) / 1.055f, 2.4f);
			};
			auto texel = [&](int x, int y, int channel)
			{
				x = (x + map.Width) % map.Width;
				y = (y + map.Height) % map.Height;
				return linear(map.Pixels[(static_cast<std::size_t>(y) * map.Width + x) * map.Components + channel]);
			};
			std::vector<float> colors;
			colors.reserve(uv.size() / 2 * 3);
			for (std::size_t i = 0; i < uv.size(); i += 2)
			{
				const float u = uv[i], v = uv[i + 1];
				if (!std::isfinite(u) || !std::isfinite(v))
				{
					colors.insert(colors.end(), 3, 1.0f);
					continue;
				}
				const float x = (u - std::floor(u)) * map.Width - 0.5f;
				const float y = (v - std::floor(v)) * map.Height - 0.5f;
				const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
				const float fx = x - x0, fy = y - y0;
				for (int c = 0; c < 3; ++c)
				{
					const float a = (1 - fx) * texel(x0, y0, c) + fx * texel(x0 + 1, y0, c);
					const float b = (1 - fx) * texel(x0, y0 + 1, c) + fx * texel(x0 + 1, y0 + 1, c);
					colors.push_back(std::clamp((1 - fy) * a + fy * b, 0.0f, 1.0f));
				}
			}
			return colors;
		}

		void AppendImages(const LoadedScene& scene, tinygltf::Model& model)
		{
			// Single shared sampler: REPEAT on both axes (matches legacy D3D WRAP behavior)
			{
				tinygltf::Sampler sampler;
				sampler.wrapS = TINYGLTF_TEXTURE_WRAP_REPEAT;
				sampler.wrapT = TINYGLTF_TEXTURE_WRAP_REPEAT;
				model.samplers.push_back(std::move(sampler));
			}

			for (const LoadedTexture& texture : scene.Textures)
			{
				tinygltf::Image image;
				image.name = GltfName(texture.Name);
				image.width = texture.Width;
				image.height = texture.Height;
				image.component = texture.Components;
				image.bits = 8;
				image.pixel_type = TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE;
				image.mimeType = texture.MimeType.empty() ? "image/png" : texture.MimeType;
				image.image = texture.Pixels;
				model.images.push_back(std::move(image));

				tinygltf::Texture gltfTexture;
				gltfTexture.name = GltfName(texture.Name);
				gltfTexture.source = static_cast<int>(model.images.size() - 1);
				gltfTexture.sampler = 0; // shared REPEAT sampler
				model.textures.push_back(std::move(gltfTexture));
			}
		}

		void AppendMaterials(const LoadedScene& scene, tinygltf::Model& model, const bool embedTextures, const bool diagnosticDoubleSided, const bool forceOpaque)
		{
			for (const LoadedMaterial& sourceMaterial : scene.Materials)
			{
				tinygltf::Material material;
				material.name = GltfName(sourceMaterial.Name);
				const double opacity = (embedTextures && !forceOpaque) ? sourceMaterial.Opacity : 1.0;
				material.pbrMetallicRoughness.baseColorFactor = { 0.8, 0.8, 0.8, opacity };
				material.doubleSided = diagnosticDoubleSided ? true : sourceMaterial.DoubleSided;

				if (!embedTextures)
				{
					// Raw export mode: remove textures, but keep the rest of the
					// material behavior predictable for topology inspection.
					material.alphaMode = "OPAQUE";
				}
				else if (forceOpaque)
				{
					material.alphaMode = "OPAQUE";
				}
				else
				{
					if (sourceMaterial.AlphaMask)
					{
						material.alphaMode = "MASK";
						material.alphaCutoff = sourceMaterial.AlphaCutoff;
					}
					else
					{
						material.alphaMode = sourceMaterial.AlphaBlend ? "BLEND" : "OPAQUE";
					}
				}

				if (embedTextures &&
					sourceMaterial.BaseColorTextureIndex >= 0 &&
					sourceMaterial.BaseColorTextureIndex < static_cast<int>(model.textures.size()))
				{
					tinygltf::TextureInfo textureInfo;
					textureInfo.index = sourceMaterial.BaseColorTextureIndex;
					textureInfo.texCoord = 0;
					material.pbrMetallicRoughness.baseColorTexture = textureInfo;
				}

				if (embedTextures && sourceMaterial.LightmapTextureIndex >= 0)
				{
					material.extras = tinygltf::Value(tinygltf::Value::Object{
						{ "lightmapTexture", tinygltf::Value(sourceMaterial.LightmapTextureIndex) },
						{ "lightmapTexCoord", tinygltf::Value(1) }
					});
				}
				if (embedTextures && (sourceMaterial.Form[0] || sourceMaterial.Form[1]))
				{
					using V = tinygltf::Value;
					V::Array layers;
					for (int i = 0; i < 2; ++i)
					{
						int texture = i ? sourceMaterial.LayerTextureIndex : sourceMaterial.BaseColorTextureIndex;
						if (texture < 0 && !sourceMaterial.Form[i]) continue;
						layers.emplace_back(V::Object{
							{ "texture", V(texture) }, { "texCoord", V(i) },
							{ "form", V(sourceMaterial.Form[i]) }, { "operation", V(sourceMaterial.Operation[i]) }
						});
					}
					if (!material.extras.IsObject()) material.extras = V(V::Object{});
					material.extras.Get<V::Object>()["legacyUv"] = V(layers);
				}
				model.materials.push_back(std::move(material));
			}
		}
	}

	LoadedScene CreateBootstrapScene()
	{
		LoadedScene scene;
		scene.Name = "BootstrapScene";

		LoadedNode rootNode;
		rootNode.Name = "Root";
		scene.Nodes.push_back(rootNode);

		LoadedNode childNode;
		childNode.Name = "Placeholder";
		childNode.ParentIndex = 0;
		scene.Nodes.push_back(childNode);

		return scene;
	}

	bool TinyGltfWriter::Write(
		const LoadedScene& scene,
		const std::filesystem::path& outputPath,
		std::string& error,
		const bool embedTextures,
		const bool diagnosticDoubleSided,
		const bool omitNormals,
		const bool forceOpaque) const
	{
		std::filesystem::path parentDirectory = outputPath.parent_path();
		if (!parentDirectory.empty())
		{
			std::error_code createError;
			std::filesystem::create_directories(parentDirectory, createError);
			if (createError)
			{
				error = "Failed to create output directory: " + parentDirectory.string();
				return false;
			}
		}

		tinygltf::Model model;
		model.asset.version = "2.0";
		model.asset.generator = "AssetExporter offline bootstrap";

		if (embedTextures)
		{
			AppendImages(scene, model);
		}
		AppendMaterials(scene, model, embedTextures, diagnosticDoubleSided, forceOpaque);

		const bool writeBinary = (outputPath.extension() == ".glb");

		tinygltf::Buffer buffer;
		buffer.name = "buffer0";

		for (const LoadedMesh& sourceMesh : scene.Meshes)
		{
			tinygltf::Mesh mesh;
			mesh.name = GltfName(sourceMesh.Name);

			for (const LoadedPrimitive& sourcePrimitive : sourceMesh.Primitives)
			{
				if (sourcePrimitive.Positions.empty() || sourcePrimitive.Indices.empty())
				{
					continue;
				}

				Align4(buffer.data);
				const std::size_t positionOffset = buffer.data.size();
				AppendRaw(buffer.data, sourcePrimitive.Positions);
				const int positionView = CreateBufferView(model, TINYGLTF_TARGET_ARRAY_BUFFER, positionOffset, sourcePrimitive.Positions.size() * sizeof(float));
				const int positionAccessor = CreateAccessor(
					model,
					positionView,
					TINYGLTF_COMPONENT_TYPE_FLOAT,
					static_cast<int>(sourcePrimitive.Positions.size() / 3),
					TINYGLTF_TYPE_VEC3,
					ComputeMin3(sourcePrimitive.Positions),
					ComputeMax3(sourcePrimitive.Positions));

				int normalAccessor = -1;
				if (!omitNormals && !sourcePrimitive.Normals.empty())
				{
					Align4(buffer.data);
					const std::size_t normalOffset = buffer.data.size();
					AppendRaw(buffer.data, sourcePrimitive.Normals);
					const int normalView = CreateBufferView(model, TINYGLTF_TARGET_ARRAY_BUFFER, normalOffset, sourcePrimitive.Normals.size() * sizeof(float));
					normalAccessor = CreateAccessor(
						model,
						normalView,
						TINYGLTF_COMPONENT_TYPE_FLOAT,
						static_cast<int>(sourcePrimitive.Normals.size() / 3),
						TINYGLTF_TYPE_VEC3,
						ComputeMin3(sourcePrimitive.Normals),
						ComputeMax3(sourcePrimitive.Normals));
				}

				int texCoordAccessor = -1;
				if (!sourcePrimitive.TexCoords0.empty())
				{
					Align4(buffer.data);
					const std::size_t texCoordOffset = buffer.data.size();
					AppendRaw(buffer.data, sourcePrimitive.TexCoords0);
					const int texCoordView = CreateBufferView(model, TINYGLTF_TARGET_ARRAY_BUFFER, texCoordOffset, sourcePrimitive.TexCoords0.size() * sizeof(float));
					texCoordAccessor = CreateAccessor(
						model,
						texCoordView,
						TINYGLTF_COMPONENT_TYPE_FLOAT,
						static_cast<int>(sourcePrimitive.TexCoords0.size() / 2),
						TINYGLTF_TYPE_VEC2,
						ComputeMin2(sourcePrimitive.TexCoords0),
						ComputeMax2(sourcePrimitive.TexCoords0));
				}

				Align4(buffer.data);
				const std::size_t indexOffset = buffer.data.size();
				AppendRaw(buffer.data, sourcePrimitive.Indices);
				const int indexView = CreateBufferView(model, TINYGLTF_TARGET_ELEMENT_ARRAY_BUFFER, indexOffset, sourcePrimitive.Indices.size() * sizeof(unsigned int));
				const int indexAccessor = CreateAccessor(
					model,
					indexView,
					TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT,
					static_cast<int>(sourcePrimitive.Indices.size()),
					TINYGLTF_TYPE_SCALAR,
					{0.0},
					{static_cast<double>(sourcePrimitive.Indices.empty() ? 0 : *std::max_element(sourcePrimitive.Indices.begin(), sourcePrimitive.Indices.end()))});

				int jointsAccessor = -1;
				int weightsAccessor = -1;
				if (!sourcePrimitive.Joints0.empty())
				{
					Align4(buffer.data);
					const std::size_t jointsOffset = buffer.data.size();
					AppendRaw(buffer.data, sourcePrimitive.Joints0);
					const int jointsView = CreateBufferView(model, TINYGLTF_TARGET_ARRAY_BUFFER, jointsOffset, sourcePrimitive.Joints0.size() * sizeof(unsigned short));
					jointsAccessor = CreateAccessor(model, jointsView, TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT,
						static_cast<int>(sourcePrimitive.Joints0.size() / 4), TINYGLTF_TYPE_VEC4, {}, {});

					Align4(buffer.data);
					const std::size_t weightsOffset = buffer.data.size();
					AppendRaw(buffer.data, sourcePrimitive.Weights0);
					const int weightsView = CreateBufferView(model, TINYGLTF_TARGET_ARRAY_BUFFER, weightsOffset, sourcePrimitive.Weights0.size() * sizeof(float));
					weightsAccessor = CreateAccessor(model, weightsView, TINYGLTF_COMPONENT_TYPE_FLOAT,
						static_cast<int>(sourcePrimitive.Weights0.size() / 4), TINYGLTF_TYPE_VEC4, {}, {});
				}

				tinygltf::Primitive primitive;
				primitive.mode = TINYGLTF_MODE_TRIANGLES;
				primitive.indices = indexAccessor;
				primitive.attributes["POSITION"] = positionAccessor;
				if (normalAccessor >= 0)
				{
					primitive.attributes["NORMAL"] = normalAccessor;
				}
				if (texCoordAccessor >= 0)
				{
					primitive.attributes["TEXCOORD_0"] = texCoordAccessor;
				}
				if (jointsAccessor >= 0)
				{
					primitive.attributes["JOINTS_0"] = jointsAccessor;
				}
				if (weightsAccessor >= 0)
				{
					primitive.attributes["WEIGHTS_0"] = weightsAccessor;
				}
				if (sourcePrimitive.MaterialIndex >= 0 && sourcePrimitive.MaterialIndex < static_cast<int>(model.materials.size()))
				{
					primitive.material = sourcePrimitive.MaterialIndex;
					const int lightmap = scene.Materials[primitive.material].LightmapTextureIndex;
					if (embedTextures && (lightmap >= 0 || scene.Materials[primitive.material].LayerTextureIndex >= 0))
					{
						const auto& uv = sourcePrimitive.TexCoords1;
						if (uv.size() != sourcePrimitive.Positions.size() / 3 * 2)
						{
							error = "Missing lightmap coordinates in " + sourceMesh.Name;
							return false;
						}
						auto attribute = [&](const char* name, const std::vector<float>& data, int type)
						{
							Align4(buffer.data);
							const auto offset = buffer.data.size();
							AppendRaw(buffer.data, data);
							const int view = CreateBufferView(model, TINYGLTF_TARGET_ARRAY_BUFFER, offset,
								data.size() * sizeof(float));
							primitive.attributes[name] = CreateAccessor(model, view, TINYGLTF_COMPONENT_TYPE_FLOAT,
								static_cast<int>(uv.size() / 2), type, {}, {});
						};
						attribute("TEXCOORD_1", uv, TINYGLTF_TYPE_VEC2);
						if (lightmap >= 0) attribute("COLOR_0", LightmapColors(scene.Textures[lightmap], uv), TINYGLTF_TYPE_VEC3);
					}
				}

				mesh.primitives.push_back(std::move(primitive));
			}

			model.meshes.push_back(std::move(mesh));
		}

		// GLB: embed images as binary buffer views in the shared buffer.
		// GLTF: write each texture as a separate PNG file next to the output and reference by URI.
		if (writeBinary)
		{
			for (tinygltf::Image& image : model.images)
			{
				if (image.image.empty() || image.bufferView >= 0) continue;

				std::vector<unsigned char> pngBytes;
				stbi_write_png_to_func(
					[](void* context, void* data, int size)
					{
						auto* out = static_cast<std::vector<unsigned char>*>(context);
						const auto* bytes = static_cast<const unsigned char*>(data);
						out->insert(out->end(), bytes, bytes + size);
					},
					&pngBytes,
					image.width, image.height, image.component,
					image.image.data(), image.width * image.component);

				if (pngBytes.empty()) continue;

				Align4(buffer.data);
				const std::size_t pngOffset = buffer.data.size();
				buffer.data.insert(buffer.data.end(), pngBytes.begin(), pngBytes.end());
				const int viewIndex = CreateBufferView(model, 0, pngOffset, pngBytes.size());
				image.bufferView = viewIndex;
				image.uri.clear();
				image.image.clear();
			}
		}
		else
		{
			const std::filesystem::path outDir = outputPath.parent_path();
			for (tinygltf::Image& image : model.images)
			{
				if (image.image.empty()) continue;

				const std::string pngName = image.name + ".png";
				const std::filesystem::path pngPath = outDir.empty() ? std::filesystem::path(pngName) : (outDir / pngName);

				stbi_write_png(pngPath.string().c_str(),
					image.width, image.height, image.component,
					image.image.data(), image.width * image.component);

				image.uri = pngName;
				image.image.clear();
				image.mimeType = "image/png";
			}
		}

		// Write skin if there are joints.
		if (!scene.SkinJointNodeIndices.empty())
		{
			Align4(buffer.data);
			const std::size_t ibmOffset = buffer.data.size();
			AppendRaw(buffer.data, scene.InverseBindMatrices);
			const int ibmView = CreateBufferView(model, 0, ibmOffset, scene.InverseBindMatrices.size() * sizeof(float));
			const int ibmAccessor = CreateAccessor(model, ibmView, TINYGLTF_COMPONENT_TYPE_FLOAT,
				static_cast<int>(scene.SkinJointNodeIndices.size()), TINYGLTF_TYPE_MAT4, {}, {});

			tinygltf::Skin skin;
			skin.name = scene.Name + "_skin";
			skin.inverseBindMatrices = ibmAccessor;
			skin.joints = scene.SkinJointNodeIndices;
			model.skins.push_back(std::move(skin));
		}

		model.buffers.push_back(std::move(buffer));

		std::map<int, std::vector<int>> childMap;
		for (int nodeIndex = 0; nodeIndex < static_cast<int>(scene.Nodes.size()); ++nodeIndex)
		{
			const LoadedNode& sourceNode = scene.Nodes[static_cast<std::size_t>(nodeIndex)];
			if (sourceNode.ParentIndex >= 0)
			{
				childMap[sourceNode.ParentIndex].push_back(nodeIndex);
			}
		}

		for (int nodeIndex = 0; nodeIndex < static_cast<int>(scene.Nodes.size()); ++nodeIndex)
		{
			const LoadedNode& sourceNode = scene.Nodes[static_cast<std::size_t>(nodeIndex)];

			tinygltf::Node node;
			node.name = GltfName(sourceNode.Name);

			if (sourceNode.MeshIndex >= 0 && sourceNode.MeshIndex < static_cast<int>(model.meshes.size()))
			{
				node.mesh = sourceNode.MeshIndex;
			}

			if (sourceNode.SkinIndex >= 0 && sourceNode.SkinIndex < static_cast<int>(model.skins.size()))
			{
				node.skin = sourceNode.SkinIndex;
			}

			if (sourceNode.Translation[0] != 0.0f || sourceNode.Translation[1] != 0.0f || sourceNode.Translation[2] != 0.0f)
			{
				node.translation = {
					static_cast<double>(sourceNode.Translation[0]),
					static_cast<double>(sourceNode.Translation[1]),
					static_cast<double>(sourceNode.Translation[2]),
				};
			}

			if (sourceNode.Rotation[0] != 0.0f ||
				sourceNode.Rotation[1] != 0.0f ||
				sourceNode.Rotation[2] != 0.0f ||
				sourceNode.Rotation[3] != 1.0f)
			{
				node.rotation = {
					static_cast<double>(sourceNode.Rotation[0]),
					static_cast<double>(sourceNode.Rotation[1]),
					static_cast<double>(sourceNode.Rotation[2]),
					static_cast<double>(sourceNode.Rotation[3]),
				};
			}

			if (sourceNode.Scale[0] != 1.0f || sourceNode.Scale[1] != 1.0f || sourceNode.Scale[2] != 1.0f)
			{
				node.scale = {
					static_cast<double>(sourceNode.Scale[0]),
					static_cast<double>(sourceNode.Scale[1]),
					static_cast<double>(sourceNode.Scale[2]),
				};
			}

			const auto childrenIt = childMap.find(nodeIndex);
			if (childrenIt != childMap.end())
			{
				node.children = childrenIt->second;
			}

			model.nodes.push_back(std::move(node));
		}

		tinygltf::Scene gltfScene;
		gltfScene.name = GltfName(scene.Name);
		if (!scene.Lights.empty())
		{
			using V = tinygltf::Value;
			V::Array lights;
			for (const auto& l : scene.Lights)
				lights.emplace_back(V::Object{
					{ "flags", V(l.Flags) }, { "range", V(l.Range) },
					{ "position", V(V::Array{ V(l.X), V(l.Y), V(l.Z) }) },
					{ "rgb", V(V::Array{ V(l.R), V(l.G), V(l.B) }) }
				});
			gltfScene.extras = V(V::Object{ { "legacyLights", V(lights) } });
		}
		for (int nodeIndex = 0; nodeIndex < static_cast<int>(scene.Nodes.size()); ++nodeIndex)
		{
			if (scene.Nodes[static_cast<std::size_t>(nodeIndex)].ParentIndex < 0)
			{
				gltfScene.nodes.push_back(nodeIndex);
			}
		}

		model.scenes.push_back(std::move(gltfScene));
		model.defaultScene = 0;

		// Write animations.
		for (const LoadedAnimation& srcAnim : scene.Animations)
		{
			tinygltf::Animation anim;
			anim.name = GltfName(srcAnim.Name);
			if (srcAnim.InxEntry >= 0)
			{
				// INX event ticks are offsets within the clip, not the merged SMB.
				tinygltf::Value::Array times;
				for (auto tick : srcAnim.EventTicks)
					times.emplace_back(tick / 4800.0);
				tinygltf::Value::Object metadata{
					{ "inxEntry", tinygltf::Value(srcAnim.InxEntry) },
					{ "loop", tinygltf::Value(srcAnim.Loop) },
					{ "eventSeconds", tinygltf::Value(std::move(times)) }
				};
				if (!srcAnim.ItemIndices.empty())
				{
					tinygltf::Value::Array indices;
					for (int item : srcAnim.ItemIndices) indices.emplace_back(item);
					metadata.emplace("itemIndices", tinygltf::Value(std::move(indices)));
				}
				anim.extras = tinygltf::Value(std::move(metadata));
			}
			else if (srcAnim.Loop)
				anim.extras = tinygltf::Value(tinygltf::Value::Object{{"loop", tinygltf::Value(true)}});

			for (const LoadedAnimationChannel& srcChan : srcAnim.Channels)
			{
				if (srcChan.Sampler.Times.empty())
				{
					continue;
				}

				// Times accessor (INPUT)
				tinygltf::Buffer& buf = model.buffers[0];
				Align4(buf.data);
				const std::size_t timesOffset = buf.data.size();
				AppendRaw(buf.data, srcChan.Sampler.Times);
				const int timesView = CreateBufferView(model, 0, timesOffset, srcChan.Sampler.Times.size() * sizeof(float));
				const float minTime = *std::min_element(srcChan.Sampler.Times.begin(), srcChan.Sampler.Times.end());
				const float maxTime = *std::max_element(srcChan.Sampler.Times.begin(), srcChan.Sampler.Times.end());
				const int timesAccessor = CreateAccessor(model, timesView, TINYGLTF_COMPONENT_TYPE_FLOAT,
					static_cast<int>(srcChan.Sampler.Times.size()), TINYGLTF_TYPE_SCALAR,
					{ static_cast<double>(minTime) }, { static_cast<double>(maxTime) });

				// Values accessor (OUTPUT)
				Align4(buf.data);
				const std::size_t valuesOffset = buf.data.size();
				AppendRaw(buf.data, srcChan.Sampler.Values);
				const int valuesView = CreateBufferView(model, 0, valuesOffset, srcChan.Sampler.Values.size() * sizeof(float));
				const int valType = (srcChan.Path == "rotation") ? TINYGLTF_TYPE_VEC4 : TINYGLTF_TYPE_VEC3;
				const int valCount = static_cast<int>(srcChan.Sampler.Values.size()) / ((srcChan.Path == "rotation") ? 4 : 3);
				const int valuesAccessor = CreateAccessor(model, valuesView, TINYGLTF_COMPONENT_TYPE_FLOAT,
					valCount, valType, {}, {});

				tinygltf::AnimationSampler sampler;
				sampler.input = timesAccessor;
				sampler.output = valuesAccessor;
				sampler.interpolation = "LINEAR";
				const int samplerIdx = static_cast<int>(anim.samplers.size());
				anim.samplers.push_back(std::move(sampler));

				tinygltf::AnimationChannel chan;
				chan.sampler = samplerIdx;
				chan.target_node = srcChan.NodeIndex;
				chan.target_path = srcChan.Path;
				anim.channels.push_back(std::move(chan));
			}

			if (!anim.channels.empty())
			{
				model.animations.push_back(std::move(anim));
			}
		}

		// For GLTF: set external buffer URI so TinyGLTF writes it as a separate .bin file.
		if (!writeBinary && !model.buffers.empty())
		{
			model.buffers[0].uri = outputPath.stem().string() + ".bin";
		}

		tinygltf::TinyGLTF gltf;
		const bool embedImages  = writeBinary;
		const bool embedBuffers = writeBinary;
		if (!gltf.WriteGltfSceneToFile(&model, outputPath.string(), embedImages, embedBuffers, false, writeBinary))
		{
			error = "TinyGLTF failed to write the output file.";
			return false;
		}

		return true;
	}
}
