#pragma once

#include <vector>
#include "MatrixVector.h"

struct MODEL;

enum class AmbientOcclusionTarget
{
	VehicleBody,
	Tire,
	Brake,
	Course
};

// Transforms map model coordinates in OBJ units into the same vehicle space.
struct AmbientOcclusionInstance
{
	const MODEL* m_Model{};
	float m_Scale{};
	Matrix44 m_Transform = Matrix44::Identity();
};

struct AmbientOcclusionPose
{
	Matrix44 m_TargetTransform = Matrix44::Identity();
	std::vector<AmbientOcclusionInstance> m_Occluders;
};

// Bakes visibility into the packed vertex AO channel. Positions in MODEL are
// normalized by modelScale, while the bake distance is expressed in OBJ units.
bool BakeVertexAmbientOcclusion(MODEL& model, float modelScale, AmbientOcclusionTarget target,
	const std::vector<AmbientOcclusionPose>& poses = {});
