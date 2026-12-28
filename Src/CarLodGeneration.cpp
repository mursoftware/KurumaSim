#include "Pch.h"

#include <cstdio>
#include <cstring>
#include <sstream>

#include "Model.h"
#include "QuadricLod.h"

namespace
{
	// Appended to the existing objbin layout. Older readers ignore the trailer.
	constexpr DWORD LodMagic = 0x31444C51; // QLD1
	constexpr DWORD LodVersion = 3;

	struct LodStamp
	{
		DWORD m_Magic{};
		DWORD m_Version{};
		DWORD m_Level{};
		DWORD m_SourceSizeLow{}, m_SourceSizeHigh{};
		FILETIME m_SourceTime{};
		DWORD m_MaterialSizeLow{}, m_MaterialSizeHigh{};
		FILETIME m_MaterialTime{};
	};

	struct ModelData
	{
		MODEL m_Model{};

		~ModelData()
		{
			delete[] m_Model.VertexArray;
			delete[] m_Model.IndexArray;
			delete[] m_Model.SubsetArray;
		}
	};

	bool GetFileInfo(const std::string& path, WIN32_FILE_ATTRIBUTE_DATA& info)
	{
		return GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &info)
			&& !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY);
	}

	bool IsLfsPointer(const std::string& path)
	{
		constexpr char header[] = "version https://git-lfs.github.com/spec/v1";
		std::ifstream file(path, std::ios::binary);
		char bytes[sizeof(header) - 1]{};
		return file.read(bytes, sizeof(bytes)) && memcmp(bytes, header, sizeof(bytes)) == 0;
	}

	std::string Stem(const std::string& path)
	{
		const size_t dot = path.find_last_of('.');
		return dot == std::string::npos ? path : path.substr(0, dot);
	}

	std::string LodPath(const std::string& source, int level)
	{
		return Stem(source) + "_" + std::to_string(level) + ".objbin";
	}

	// Some Blender exports keep the material library beside the level-zero file.
	std::string MaterialPath(const std::string& source, bool& missing)
	{
		missing = false;
		std::ifstream file(source);
		std::string line;
		while (std::getline(file, line))
		{
			std::istringstream tokens(line);
			std::string command, name;
			if (!(tokens >> command) || command != "mtllib" || !(tokens >> name))
				continue;

			const size_t separator = source.find_last_of("\\/");
			const std::string directory = separator == std::string::npos ? "." : source.substr(0, separator);
			std::string path = directory + "\\" + name;
			WIN32_FILE_ATTRIBUTE_DATA info{};
			if (GetFileInfo(path, info))
				return path;

			path = Stem(source) + "_0.mtl";
			if (GetFileInfo(path, info))
				return path;
			missing = true;
			return {};
		}
		return {};
	}

	bool ReadStamp(const std::string& path, int level, const LodStamp* expected)
	{
		HANDLE file = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
			nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE)
			return false;

		LARGE_INTEGER offset{};
		offset.QuadPart = -static_cast<LONGLONG>(sizeof(LodStamp));
		LodStamp stamp{};
		DWORD read{};
		const bool valid = SetFilePointerEx(file, offset, nullptr, FILE_END)
			&& ReadFile(file, &stamp, sizeof(stamp), &read, nullptr) && read == sizeof(stamp)
			&& stamp.m_Magic == LodMagic && stamp.m_Version == LodVersion
			&& stamp.m_Level == static_cast<DWORD>(level)
			&& (!expected || memcmp(&stamp, expected, sizeof(stamp)) == 0);
		CloseHandle(file);
		return valid;
	}

	bool WriteBytes(HANDLE file, const void* data, size_t size)
	{
		const auto* bytes = static_cast<const unsigned char*>(data);
		while (size)
		{
			const DWORD count = static_cast<DWORD>(min(size, size_t(1) << 30));
			DWORD written{};
			if (!WriteFile(file, bytes, count, &written, nullptr) || written != count)
				return false;
			bytes += count;
			size -= count;
		}
		return true;
	}

	bool WriteLod(const std::string& path, float scale, const MODEL& model, const LodStamp& stamp)
	{
		// Publish only complete files. A failed generation leaves the old file intact.
		HANDLE file = INVALID_HANDLE_VALUE;
		std::string temporary;
		for (unsigned attempt = 0; attempt < 32 && file == INVALID_HANDLE_VALUE; ++attempt)
		{
			temporary = path + ".tmp." + std::to_string(GetCurrentProcessId()) + "." + std::to_string(attempt);
			file = CreateFileA(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
				FILE_ATTRIBUTE_NORMAL, nullptr);
		}
		if (file == INVALID_HANDLE_VALUE)
			return false;

		bool ok = WriteBytes(file, &scale, sizeof(scale))
			&& WriteBytes(file, &model.VertexNum, sizeof(model.VertexNum))
			&& WriteBytes(file, model.VertexArray, sizeof(VERTEX_3D) * size_t(model.VertexNum))
			&& WriteBytes(file, &model.IndexNum, sizeof(model.IndexNum))
			&& WriteBytes(file, model.IndexArray, sizeof(unsigned) * size_t(model.IndexNum))
			&& WriteBytes(file, &model.SubsetNum, sizeof(model.SubsetNum))
			&& WriteBytes(file, model.SubsetArray, sizeof(MODEL_SUBSET) * size_t(model.SubsetNum))
			&& WriteBytes(file, &stamp, sizeof(stamp));
		if (ok)
			ok = FlushFileBuffers(file) != 0;
		CloseHandle(file);

		if (ok)
			ok = MoveFileExA(temporary.c_str(), path.c_str(),
				MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
		if (!ok)
			DeleteFileA(temporary.c_str());
		return ok;
	}

	void LogLod(const std::string& message)
	{
		OutputDebugStringA(("[Car LOD] " + message + "\n").c_str());
	}
}

bool Model::EnsureCarLods(const std::string& sourceFileName)
{
	static std::mutex mutex;
	std::lock_guard<std::mutex> lock(mutex);

	WIN32_FILE_ATTRIBUTE_DATA sourceInfo{}, materialInfo{};
	// An unexpanded LFS pointer cannot be imported as an OBJ.
	const bool sourceExists = GetFileInfo(sourceFileName, sourceInfo) && !IsLfsPointer(sourceFileName);
	LodStamp stamp{};
	stamp.m_Magic = LodMagic;
	stamp.m_Version = LodVersion;
	if (sourceExists)
	{
		bool missingMaterial = false;
		const std::string material = MaterialPath(sourceFileName, missingMaterial);
		if (missingMaterial || (!material.empty() && !GetFileInfo(material, materialInfo)))
		{
			LogLod("Material library missing for " + sourceFileName);
			return false;
		}
		stamp.m_SourceSizeLow = sourceInfo.nFileSizeLow;
		stamp.m_SourceSizeHigh = sourceInfo.nFileSizeHigh;
		stamp.m_SourceTime = sourceInfo.ftLastWriteTime;
		stamp.m_MaterialSizeLow = materialInfo.nFileSizeLow;
		stamp.m_MaterialSizeHigh = materialInfo.nFileSizeHigh;
		stamp.m_MaterialTime = materialInfo.ftLastWriteTime;
	}

	bool needed[5]{};
	int lastLevel = -1;
	for (int level = 0; level < 5; ++level)
	{
		// Legacy binaries have no stamp and are never accepted as generated LODs.
		LodStamp levelStamp = stamp;
		levelStamp.m_Level = static_cast<DWORD>(level);
		needed[level] = !ReadStamp(LodPath(sourceFileName, level), level, sourceExists ? &levelStamp : nullptr);
		if (needed[level])
			lastLevel = level;
	}
	if (lastLevel < 0)
		return true;
	if (!sourceExists)
	{
		LogLod("Source OBJ missing or not expanded by Git LFS: " + sourceFileName);
		return false;
	}

	LogLod("Generating from " + sourceFileName);
	try
	{
		Model importer;
		importer.m_AO = true;
		ModelData source;
		importer.LoadObj(sourceFileName.c_str(), &source.m_Model);
		if (!(importer.m_Size > 0.0f) || !source.m_Model.VertexNum || !source.m_Model.IndexNum || !source.m_Model.SubsetNum)
		{
			LogLod("Invalid source OBJ: " + sourceFileName);
			return false;
		}

		auto save = [&](int level, const MODEL& model)
		{
			if (!needed[level])
				return true;
			LodStamp levelStamp = stamp;
			levelStamp.m_Level = static_cast<DWORD>(level);
			const std::string path = LodPath(sourceFileName, level);
			if (!WriteLod(path, importer.m_Size, model, levelStamp))
			{
				LogLod("Could not write " + path);
				return false;
			}
			LogLod(path + " (" + std::to_string(model.IndexNum / 3) + " triangles)");
			return true;
		};

		if (!save(0, source.m_Model))
			return false;
		return lastLevel == 0 || BuildQuadricLods(source.m_Model, 4, save);
	}
	catch (const std::exception& error)
	{
		LogLod("Generation failed for " + sourceFileName + ": " + error.what());
		return false;
	}
}

void Model::LoadCarLods(const std::string& baseName, std::shared_ptr<Model> (&models)[5],
	int firstPriority, int otherPriority)
{
	const std::string source = baseName + ".obj";
	const bool ready = EnsureCarLods(source);
	for (int level = 4; level >= 0; --level)
	{
		const std::string path = LodPath(source, level);
		// Do not hand an old binary to the normal model loader after a failure.
		if (ready)
			models[level] = LoadShared(path.c_str(), level == 4 ? firstPriority : otherPriority, true);
		else
			models[level] = std::make_shared<Model>();
	}
}
