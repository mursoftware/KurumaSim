#pragma once

struct MODEL;

enum class AmbientOcclusionTarget
{
	VehicleBody,
	Tire,
	Brake,
	Course
};

// Bakes visibility into the packed vertex AO channel. Positions in MODEL are
// normalized by modelScale, while the bake distance is expressed in OBJ units.
bool BakeVertexAmbientOcclusion(MODEL& model, float modelScale, AmbientOcclusionTarget target);
