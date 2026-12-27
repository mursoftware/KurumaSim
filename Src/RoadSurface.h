#pragma once

#include <array>
#include <cstddef>

enum class RoadSurface : std::size_t
{
	Asphalt,
	Kerb,
	Soil,
	Grass,
	Count
};

struct RoadSurfaceFriction
{
	float StaticScale;
	float SlidingScale;
};

constexpr std::size_t RoadSurfaceIndex(RoadSurface surface)
{
	return static_cast<std::size_t>(surface);
}

constexpr std::size_t RoadSurfaceCount = RoadSurfaceIndex(RoadSurface::Count);

// Scales preserve each tire's configured friction on asphalt.
constexpr std::array<RoadSurfaceFriction, RoadSurfaceCount> RoadSurfaceFrictionScales = {{
	{ 1.00f, 1.00f },
	{ 0.90f, 0.88f },
	{ 0.65f, 0.60f },
	{ 0.45f, 0.40f }
}};

constexpr char RoadSurfaceLower(char value)
{
	return value >= 'A' && value <= 'Z' ? static_cast<char>(value + ('a' - 'A')) : value;
}

constexpr bool RoadSurfaceNameEquals(const char* value, const char* expected)
{
	while (*value && *expected)
	{
		if (RoadSurfaceLower(*value++) != RoadSurfaceLower(*expected++))
			return false;
	}
	return *value == *expected;
}

constexpr bool RoadSurfaceNameStartsWith(const char* value, const char* prefix)
{
	while (*prefix)
	{
		if (!*value || RoadSurfaceLower(*value++) != RoadSurfaceLower(*prefix++))
			return false;
	}
	return true;
}

constexpr RoadSurface ClassifyRoadSurface(const char* object, const char* material)
{
	// The Tsukuba gravel runoff uses Stone, while Forest uses Grass and Road.
	if (RoadSurfaceNameEquals(material, "Grass") || RoadSurfaceNameEquals(material, "Turf")
		|| RoadSurfaceNameStartsWith(object, "#Grass"))
		return RoadSurface::Grass;
	if (RoadSurfaceNameEquals(material, "Soil") || RoadSurfaceNameEquals(material, "Dirt")
		|| RoadSurfaceNameEquals(material, "Gravel") || RoadSurfaceNameEquals(material, "Stone")
		|| RoadSurfaceNameStartsWith(object, "#Soil") || RoadSurfaceNameStartsWith(object, "#Dirt"))
		return RoadSurface::Soil;
	if (RoadSurfaceNameStartsWith(object, "#Kerb_") || RoadSurfaceNameStartsWith(object, "#Curb_")
		|| RoadSurfaceNameEquals(material, "Kerb") || RoadSurfaceNameEquals(material, "Curb")
		|| RoadSurfaceNameEquals(material, "KerbRubber") || RoadSurfaceNameEquals(material, "Chalk")
		|| RoadSurfaceNameEquals(material, "ChalkRubber")
		|| (RoadSurfaceNameStartsWith(object, "#MC_") && RoadSurfaceNameEquals(material, "Mint")))
		return RoadSurface::Kerb;
	return RoadSurface::Asphalt;
}
