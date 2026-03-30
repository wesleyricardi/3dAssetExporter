#pragma once

#include <filesystem>
#include <fstream>
#include <vector>

namespace AssetExporter
{
	class BinaryReader
	{
	public:
		explicit BinaryReader(const std::filesystem::path& path) : m_Stream(path, std::ios::binary)
		{
		}

		bool IsOpen() const
		{
			return m_Stream.is_open();
		}

		template <typename T>
		bool Read(T& value)
		{
			return ReadBytes(&value, sizeof(T));
		}

		template <typename T>
		bool ReadVector(std::vector<T>& values, std::size_t count)
		{
			values.resize(count);
			if (count == 0)
			{
				return true;
			}

			return ReadBytes(values.data(), sizeof(T) * count);
		}

		bool ReadBytes(void* buffer, std::size_t size)
		{
			m_Stream.read(reinterpret_cast<char*>(buffer), static_cast<std::streamsize>(size));
			return m_Stream.good();
		}

		bool Skip(std::size_t size)
		{
			m_Stream.seekg(static_cast<std::streamoff>(size), std::ios::cur);
			return m_Stream.good();
		}

		bool SeekAbsolute(std::size_t offset)
		{
			m_Stream.clear();
			m_Stream.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
			return m_Stream.good();
		}

		std::size_t Position()
		{
			return static_cast<std::size_t>(m_Stream.tellg());
		}

	private:
		std::ifstream m_Stream;
	};
}
