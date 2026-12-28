#include "Pch.h"

#include <cstring>
#include <exception>

#include "Model.h"
#include "QuadricLod.h"
#include "Setting.h"
#include "VertexAmbientOcclusion.h"

namespace
{
	// Appended to the existing objbin layout. Older readers ignore the trailer.
	constexpr DWORD LodMagic = 0x31444C51; // QLD1
	constexpr DWORD VehicleLodVersion = 12;
	constexpr DWORD LegacyLodVersion = 3;

	struct LodStamp
	{
		DWORD m_Magic{};
		DWORD m_Version{};
		DWORD m_Level{};
		DWORD m_SourceSizeLow{}, m_SourceSizeHigh{};
		FILETIME m_SourceTime{};
		DWORD m_Target{}, m_Reserved{};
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

	struct CarAoConfig
	{
		std::string m_Ini;
		std::string m_Body;
		std::string m_Tires[2];
		std::string m_Brakes[2];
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

	std::string FileStem(const std::string& path)
	{
		const std::string stem = Stem(path);
		const size_t separator = stem.find_last_of("\\/");
		return stem.substr(separator == std::string::npos ? 0 : separator + 1);
	}

	CarAoConfig ReadCarAoConfig(const std::string& source)
	{
		CarAoConfig config;
		const size_t separator = source.find_last_of("\\/");
		const std::string directory = separator == std::string::npos ? ".\\" : source.substr(0, separator + 1);
		config.m_Ini = directory + "data.ini";
		auto readModel = [&](const char* section)
		{
			const std::string name = GetPrivateProfileStdString(section, "MODEL", config.m_Ini.c_str());
			return name.empty() ? std::string{} : directory + name + ".obj";
		};
		config.m_Body = readModel("BODY");
		config.m_Tires[0] = readModel("TIRE_FRONT");
		config.m_Tires[1] = readModel("TIRE_REAR");
		config.m_Brakes[0] = readModel("BRAKE_FRONT");
		config.m_Brakes[1] = readModel("BRAKE_REAR");
		return config;
	}

	bool SamePart(const std::string& a, const std::string& b)
	{
		return !a.empty() && !b.empty() && _stricmp(FileStem(a).c_str(), FileStem(b).c_str()) == 0;
	}

	AmbientOcclusionTarget GetCarAoTarget(const std::string& source, const CarAoConfig& config)
	{
		if (SamePart(source, config.m_Body))
			return AmbientOcclusionTarget::VehicleBody;

		for (unsigned axle = 0; axle < 2; ++axle)
		{
			if (SamePart(source, config.m_Tires[axle]))
				return AmbientOcclusionTarget::Tire;
			if (SamePart(source, config.m_Brakes[axle]))
				return AmbientOcclusionTarget::Brake;
		}

		const std::string stem = Stem(source);
		const size_t separator = stem.find_last_of("\\/");
		const std::string name = stem.substr(separator == std::string::npos ? 0 : separator + 1);
		if (name.size() >= 5 && _stricmp(name.c_str() + name.size() - 5, "_tire") == 0)
			return AmbientOcclusionTarget::Tire;
		if (name.size() >= 8 && _strnicmp(name.c_str() + name.size() - 8, "_brake_", 7) == 0)
			return AmbientOcclusionTarget::Brake;

		return AmbientOcclusionTarget::VehicleBody;
	}

	bool ReadStamp(const std::string& path, int level, bool allowLegacy, AmbientOcclusionTarget target)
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
			&& stamp.m_Magic == LodMagic
			&& (stamp.m_Version == VehicleLodVersion
				|| (stamp.m_Version == 11 && target != AmbientOcclusionTarget::Brake)
				|| (stamp.m_Version == 10 && target == AmbientOcclusionTarget::VehicleBody)
				|| (stamp.m_Version == 9 && target == AmbientOcclusionTarget::VehicleBody)
				|| (allowLegacy && stamp.m_Version >= LegacyLodVersion && stamp.m_Version < VehicleLodVersion))
			&& (allowLegacy || stamp.m_Target == static_cast<DWORD>(target))
			&& stamp.m_Level == static_cast<DWORD>(level);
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
	const CarAoConfig config = ReadCarAoConfig(sourceFileName);
	const AmbientOcclusionTarget target = GetCarAoTarget(sourceFileName, config);
	LodStamp stamp{};
	stamp.m_Magic = LodMagic;
	stamp.m_Version = VehicleLodVersion;
	stamp.m_Target = static_cast<DWORD>(target);
	if (sourceExists)
	{
		const std::string material = GetMaterialPath(sourceFileName);
		if (!material.empty() && !GetFileInfo(material, materialInfo))
		{
			LogLod("Material library missing for " + sourceFileName);
			return false;
		}
		stamp.m_SourceSizeLow = sourceInfo.nFileSizeLow;
		stamp.m_SourceSizeHigh = sourceInfo.nFileSizeHigh;
		stamp.m_SourceTime = sourceInfo.ftLastWriteTime;
		stamp.m_MaterialTime = materialInfo.ftLastWriteTime;
	}

	bool needed[5]{};
	int lastLevel = -1;
	for (int level = 0; level < 5; ++level)
	{
		// The stamp identifies the LOD format and level. Source freshness uses file times.
		const std::string path = LodPath(sourceFileName, level);
		WIN32_FILE_ATTRIBUTE_DATA binaryInfo{};
		// Binary-only distributions can still use a legacy cache without an OBJ.
		needed[level] = !ReadStamp(path, level, !sourceExists, target)
			|| (sourceExists && (!GetFileInfo(path, binaryInfo)
				|| CompareFileTime(&binaryInfo.ftLastWriteTime, &sourceInfo.ftLastWriteTime) < 0
				|| CompareFileTime(&binaryInfo.ftLastWriteTime, &materialInfo.ftLastWriteTime) < 0));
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

		{
			const ULONGLONG start = GetTickCount64();
			LogLod("Baking vertex AO for " + sourceFileName);
			if (!BakeVertexAmbientOcclusion(source.m_Model, importer.m_Size, target))
			{
				LogLod("AO bake failed for " + sourceFileName);
				return false;
			}

			LogLod("Vertex AO baked in " + std::to_string(GetTickCount64() - start) + " ms");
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
