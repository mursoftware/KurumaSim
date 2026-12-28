#include "Pch.h"

#include <cstdio>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <stdexcept>

#include "Model.h"
#include "QuadricLod.h"
#include "Brake.h"
#include "Setting.h"
#include "Suspension.h"
#include "TireRB.h"
#include "VertexAmbientOcclusion.h"

namespace
{
	// Appended to the existing objbin layout. Older readers ignore the trailer.
	constexpr DWORD LodMagic = 0x31444C51; // QLD1
	constexpr DWORD LodVersion = 5;
	constexpr DWORD InstalledLodVersion = 6;
	constexpr DWORD PreviousLodVersion = 4;
	constexpr DWORD LegacyLodVersion = 3;

	struct LodStamp
	{
		DWORD m_Magic{};
		DWORD m_Version{};
		DWORD m_Level{};
		DWORD m_SourceSizeLow{}, m_SourceSizeHigh{};
		FILETIME m_SourceTime{};
		DWORD m_SceneHashLow{}, m_SceneHashHigh{};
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

	struct CarSceneConfig
	{
		std::string m_Ini;
		std::string m_Body;
		std::string m_Tires[2];
		std::string m_Brakes[2];
	};

	struct SceneModel
	{
		std::string m_Path;
		float m_Scale{};
		ModelData m_Data;
	};

	struct WheelMount
	{
		Matrix44 m_Tire;
		Matrix44 m_Brake;
		std::string m_TirePath;
		std::string m_BrakePath;
	};

	bool IsRigidTransform(const Matrix44& matrix)
	{
		for (const auto& row : matrix.M)
			for (float value : row)
				if (!std::isfinite(value))
					return false;

		const Vector3 x(matrix.M[0][0], matrix.M[0][1], matrix.M[0][2]);
		const Vector3 y(matrix.M[1][0], matrix.M[1][1], matrix.M[1][2]);
		const Vector3 z(matrix.M[2][0], matrix.M[2][1], matrix.M[2][2]);
		return fabsf(x.LengthSq() - 1.0f) < 0.001f && fabsf(y.LengthSq() - 1.0f) < 0.001f
			&& fabsf(z.LengthSq() - 1.0f) < 0.001f && fabsf(Vector3::Dot(x, y)) < 0.001f
			&& fabsf(Vector3::Dot(x, z)) < 0.001f && fabsf(Vector3::Dot(y, z)) < 0.001f;
	}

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

	template<class T>
	bool ReadSceneArray(std::ifstream& file, uint64_t& remaining, T*& array, unsigned& count)
	{
		if (remaining < sizeof(count) || !file.read(reinterpret_cast<char*>(&count), sizeof(count)))
			return false;

		remaining -= sizeof(count);
		const uint64_t bytes = uint64_t(count) * sizeof(T);
		if (!count || bytes > remaining)
			return false;

		array = new T[count];
		if (!file.read(reinterpret_cast<char*>(array), static_cast<std::streamsize>(bytes)))
			return false;

		remaining -= bytes;
		return true;
	}

	bool ReadSceneBinary(const std::string& path, SceneModel& scene)
	{
		std::ifstream file(path, std::ios::binary | std::ios::ate);
		const std::streamoff length = file.tellg();
		if (length < static_cast<std::streamoff>(sizeof(float)))
			return false;

		file.seekg(0);
		if (!file.read(reinterpret_cast<char*>(&scene.m_Scale), sizeof(scene.m_Scale))
			|| !(scene.m_Scale > 0.0f) || !std::isfinite(scene.m_Scale))
			return false;

		uint64_t remaining = static_cast<uint64_t>(length) - sizeof(scene.m_Scale);
		MODEL& model = scene.m_Data.m_Model;
		return ReadSceneArray(file, remaining, model.VertexArray, model.VertexNum)
			&& ReadSceneArray(file, remaining, model.IndexArray, model.IndexNum)
			&& ReadSceneArray(file, remaining, model.SubsetArray, model.SubsetNum);
	}

	std::string FileStem(const std::string& path)
	{
		const std::string stem = Stem(path);
		const size_t separator = stem.find_last_of("\\/");
		return stem.substr(separator == std::string::npos ? 0 : separator + 1);
	}

	CarSceneConfig ReadCarSceneConfig(const std::string& source)
	{
		CarSceneConfig config;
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

	AmbientOcclusionTarget GetCarAoTarget(const std::string& source, const CarSceneConfig& config)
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

	void HashFile(uint64_t& hash, const std::string& path)
	{
		auto append = [&](const void* data, size_t size)
		{
			const auto* bytes = static_cast<const unsigned char*>(data);
			for (size_t i = 0; i < size; ++i)
				hash = (hash ^ bytes[i]) * 1099511628211ull;
		};
		const std::string name = FileStem(path);
		append(name.c_str(), name.size() + 1);
		WIN32_FILE_ATTRIBUTE_DATA info{};
		const bool exists = !path.empty() && GetFileInfo(path, info);
		append(&exists, sizeof(exists));
		if (exists)
		{
			append(&info.nFileSizeLow, sizeof(info.nFileSizeLow));
			append(&info.nFileSizeHigh, sizeof(info.nFileSizeHigh));
			append(&info.ftLastWriteTime, sizeof(info.ftLastWriteTime));
		}
	}

	bool ReadStamp(const std::string& path, int level, DWORD version, bool allowLegacy, uint64_t sceneHash)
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
			&& (stamp.m_Version == version || (allowLegacy
				&& (stamp.m_Version == InstalledLodVersion || stamp.m_Version == LodVersion
					|| stamp.m_Version == PreviousLodVersion || stamp.m_Version == LegacyLodVersion)))
			&& (allowLegacy || stamp.m_Version != InstalledLodVersion
				|| (uint64_t(stamp.m_SceneHashHigh) << 32 | stamp.m_SceneHashLow) == sceneHash)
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
	const CarSceneConfig config = ReadCarSceneConfig(sourceFileName);
	const AmbientOcclusionTarget target = GetCarAoTarget(sourceFileName, config);
	const bool installed = SamePart(sourceFileName, config.m_Body)
		|| target == AmbientOcclusionTarget::Tire || target == AmbientOcclusionTarget::Brake;
	uint64_t sceneHash = 0;
	if (sourceExists && installed)
	{
		sceneHash = 14695981039346656037ull;
		HashFile(sceneHash, config.m_Ini);
		for (const std::string& path : { config.m_Body, config.m_Tires[0], config.m_Tires[1],
			config.m_Brakes[0], config.m_Brakes[1] })
		{
			HashFile(sceneHash, path);
			if (!path.empty())
			{
				WIN32_FILE_ATTRIBUTE_DATA info{};
				if (!GetFileInfo(path, info) || IsLfsPointer(path))
					HashFile(sceneHash, LodPath(path, 0));
				else
					HashFile(sceneHash, GetMaterialPath(path));
			}
		}
	}

	LodStamp stamp{};
	stamp.m_Magic = LodMagic;
	stamp.m_Version = installed ? InstalledLodVersion : LodVersion;
	stamp.m_SceneHashLow = static_cast<DWORD>(sceneHash);
	stamp.m_SceneHashHigh = static_cast<DWORD>(sceneHash >> 32);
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
		needed[level] = !ReadStamp(path, level, stamp.m_Version, !sourceExists, sceneHash)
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
			std::vector<std::unique_ptr<SceneModel>> sceneModels;
			std::vector<AmbientOcclusionPose> poses;
			if (installed)
			{
				if (config.m_Body.empty())
					throw std::runtime_error("Vehicle body is missing from data.ini");

				auto instance = [&](const std::string& path, const Matrix44& transform) -> AmbientOcclusionInstance
				{
					if (path.empty())
						throw std::runtime_error("Vehicle part is missing from data.ini");
					if (SamePart(path, sourceFileName))
						return { &source.m_Model, importer.m_Size, transform };

					for (const auto& entry : sceneModels)
						if (SamePart(entry->m_Path, path))
							return { &entry->m_Data.m_Model, entry->m_Scale, transform };

					auto entry = std::make_unique<SceneModel>();
					entry->m_Path = path;
					WIN32_FILE_ATTRIBUTE_DATA info{};
					if (GetFileInfo(path, info) && !IsLfsPointer(path))
					{
						const std::string material = GetMaterialPath(path);
						if (!material.empty() && (!GetFileInfo(material, info) || IsLfsPointer(material)))
							throw std::runtime_error("Scene material missing or not expanded: " + material);

						Model sceneImporter;
						sceneImporter.m_AO = true;
						sceneImporter.LoadObj(path.c_str(), &entry->m_Data.m_Model);
						entry->m_Scale = sceneImporter.m_Size;
					}
					else if (!ReadSceneBinary(LodPath(path, 0), *entry))
					{
						throw std::runtime_error("Scene OBJ and LOD 0 unavailable: " + path);
					}
					if (!(entry->m_Scale > 0.0f) || !entry->m_Data.m_Model.VertexNum
						|| !entry->m_Data.m_Model.IndexNum || !entry->m_Data.m_Model.SubsetNum)
						throw std::runtime_error("Invalid scene OBJ: " + path);

					const AmbientOcclusionInstance result{ &entry->m_Data.m_Model, entry->m_Scale, transform };
					sceneModels.push_back(std::move(entry));
					return result;
				};

				const Vector3 bodyOffset = GetPrivateProfileVector3("BODY", "OFFSET", config.m_Ini.c_str());
				const Matrix44 bodyTransform = Matrix44::TranslateXYZ(bodyOffset.X, bodyOffset.Y, bodyOffset.Z);
				if (!IsRigidTransform(bodyTransform))
					throw std::runtime_error("Invalid body offset in data.ini");
				WheelMount wheels[4];
				for (unsigned i = 0; i < 4; ++i)
				{
					const unsigned axle = i / 2;
					const float side = i % 2 ? 1.0f : -1.0f;
					const Matrix44 rest = Suspension::GetRestPose(config.m_Ini.c_str(),
						axle ? "SUSPENSION_REAR" : "SUSPENSION_FRONT", side);
					if (!IsRigidTransform(rest))
						throw std::runtime_error("Invalid suspension pose in data.ini");

					wheels[i].m_Tire = TireRB::GetModelTransform(rest, side);
					wheels[i].m_Brake = Brake::GetMountTransform(rest);
					wheels[i].m_TirePath = config.m_Tires[axle];
					wheels[i].m_BrakePath = config.m_Brakes[axle];
				}

				// Average four wheel rotations so the body and shared wheel meshes do
				// not retain a single spoke or tread position in their baked AO.
				constexpr unsigned SpinSteps = 4;
				for (unsigned spin = 0; spin < SpinSteps; ++spin)
				{
					const Matrix44 rotation = Matrix44::RotationXYZ(6.283185307179586f * spin / SpinSteps, 0.0f, 0.0f);
					for (int corner = -1; corner < 4; ++corner)
					{
						const bool body = corner < 0;
						if (body ? target != AmbientOcclusionTarget::VehicleBody
							: target == AmbientOcclusionTarget::VehicleBody)
							continue;
						if (!body && !SamePart(sourceFileName, target == AmbientOcclusionTarget::Tire
							? wheels[corner].m_TirePath : wheels[corner].m_BrakePath))
							continue;

						AmbientOcclusionPose pose;
						pose.m_TargetTransform = body ? bodyTransform : target == AmbientOcclusionTarget::Tire
							? rotation * wheels[corner].m_Tire : wheels[corner].m_Brake;
						if (!body)
							pose.m_Occluders.push_back(instance(config.m_Body, bodyTransform));

						for (unsigned i = 0; i < 4; ++i)
						{
							if (body || target != AmbientOcclusionTarget::Tire || corner != static_cast<int>(i))
								pose.m_Occluders.push_back(instance(wheels[i].m_TirePath, rotation * wheels[i].m_Tire));
							if (body || target != AmbientOcclusionTarget::Brake || corner != static_cast<int>(i))
								pose.m_Occluders.push_back(instance(wheels[i].m_BrakePath, wheels[i].m_Brake));
						}
						poses.push_back(std::move(pose));
					}
				}
				if (poses.empty())
					throw std::runtime_error("Part is not installed in data.ini: " + sourceFileName);
			}

			if (!BakeVertexAmbientOcclusion(source.m_Model, importer.m_Size, target, poses))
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
