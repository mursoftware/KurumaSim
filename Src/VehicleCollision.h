#pragma once

#include "MatrixVector.h"

class RigidBody;

struct VehicleBox
{
	Vector3 Center;
	Vector3 Axis[3];
	Vector3 HalfSize;
};

struct VehicleContact
{
	Vector3 Normal; // From the first vehicle toward the second.
	Vector3 Point;
	float Penetration{};
};

VehicleBox MakeVehicleBox(RigidBody& body, Vector3 size, Vector3 offset);
bool FindVehicleContact(const VehicleBox& a, const VehicleBox& b, VehicleContact& contact);
// Largest separating-axis gap. Positive means the boxes are separated.
float VehicleBoxSeparation(const VehicleBox& a, const VehicleBox& b);

// Applies impulses to the bodies and returns translations for the complete cars.
void ResolveVehicleContact(RigidBody& a, RigidBody& b, const VehicleContact& contact,
	Vector3& translationA, Vector3& translationB);
