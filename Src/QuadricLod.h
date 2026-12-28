#pragma once

#include <functional>

struct MODEL;

// Builds successive LODs while retaining the source material subsets.
bool BuildQuadricLods(const MODEL& source, int lastLevel,
	const std::function<bool(int, const MODEL&)>& saveLevel);
