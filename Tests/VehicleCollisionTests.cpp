#include "../Src/VehicleCollision.h"
#include "../Src/RigidBody.h"
#include <cassert>
#include <cmath>
#include <cstdio>

namespace
{
constexpr float Tolerance = 1e-4f;
const Vector3 Size(2.0f, 1.0f, 4.0f);

void InitBody(RigidBody& body, Vector3 position, float yaw = 0.0f)
{
	body.Init(position, Quaternion::RotationAxis(Vector3(0.0f, yaw, 0.0f)));
	body.CalcInertiaBox(1000.0f, Size);
}

VehicleBox Box(RigidBody& body)
{
	return MakeVehicleBox(body, Size, Vector3());
}

bool Near(float a, float b)
{
	return fabsf(a - b) < Tolerance;
}
}

int main()
{
	RigidBody a{}, b{};
	VehicleContact contact{};
	InitBody(a, Vector3());
	InitBody(b, Vector3(1.8f, 0.0f, 0.0f));
	assert(Near(VehicleBoxSeparation(Box(a), Box(b)), -0.2f));
	assert(FindVehicleContact(Box(a), Box(b), contact));
	assert(Near(contact.Penetration, 0.2f) && Near(contact.Normal.X, 1.0f));
	assert(Near(contact.Point.X, 0.9f));

	InitBody(b, Vector3(2.01f, 0.0f, 0.0f));
	assert(Near(VehicleBoxSeparation(Box(a), Box(b)), 0.01f));
	assert(!FindVehicleContact(Box(a), Box(b), contact));
	InitBody(b, Vector3(0.0f, 1.01f, 0.0f));
	assert(!FindVehicleContact(Box(a), Box(b), contact));
	InitBody(b, Vector3(3.1f, 0.0f, 3.1f), 0.78539816f);
	assert(!FindVehicleContact(Box(a), Box(b), contact));
	InitBody(b, Vector3(0.0f, 0.0f, 2.0f), 0.78539816f);
	assert(FindVehicleContact(Box(a), Box(b), contact));
	// A perpendicular car clips the end of the first car's side.
	InitBody(b, Vector3(2.8f, 0.0f, 2.0f), 1.57079633f);
	assert(FindVehicleContact(Box(a), Box(b), contact));
	assert(Near(contact.Normal.X, 1.0f));
	assert(Near(contact.Point.X, 0.9f) && Near(contact.Point.Z, 1.5f));
	const VehicleBox shifted = MakeVehicleBox(a, Size, Vector3(0.0f, -0.3f, 0.0f));
	assert(Near(shifted.Center.Y, -0.3f));

	// A centered head-on impact conserves momentum without adding rotation.
	InitBody(b, Vector3(0.0f, 0.0f, 3.9f));
	a.AddForceWorld(Vector3(0.0f, 0.0f, 10000.0f), 1.0f);
	b.AddForceWorld(Vector3(0.0f, 0.0f, -10000.0f), 1.0f);
	assert(FindVehicleContact(Box(a), Box(b), contact));
	Vector3 moveA, moveB;
	ResolveVehicleContact(a, b, contact, moveA, moveB);
	assert(Near(a.GetVelocity().Z, -1.0f) && Near(b.GetVelocity().Z, 1.0f));
	assert(a.GetAngularVelocityWorld().Length() < Tolerance);
	assert(b.GetAngularVelocityWorld().Length() < Tolerance);
	assert(moveA.Z < 0.0f && moveB.Z > 0.0f && Near(moveA.Z + moveB.Z, 0.0f));

	// An offset impact transfers angular momentum and opposes sliding.
	InitBody(a, Vector3());
	InitBody(b, Vector3(0.7f, 0.0f, 3.9f));
	a.AddForceWorld(Vector3(2000.0f, 0.0f, 10000.0f), 1.0f);
	b.AddForceWorld(Vector3(0.0f, 0.0f, -10000.0f), 1.0f);
	assert(FindVehicleContact(Box(a), Box(b), contact));
	ResolveVehicleContact(a, b, contact, moveA, moveB);
	assert(fabsf(a.GetAngularVelocityWorld().Y) > 0.01f);
	assert(a.GetVelocity().X < 2.0f && b.GetVelocity().X > 0.0f);
	assert(Near(a.GetVelocity().X + b.GetVelocity().X, 2.0f));
	assert(Near(a.GetVelocity().Z + b.GetVelocity().Z, 0.0f));

	// At the simulation step rate, a fast rear-end impact is detected and resolved.
	InitBody(a, Vector3(0.0f, 0.0f, -6.0f));
	InitBody(b, Vector3());
	a.AddForceWorld(Vector3(0.0f, 0.0f, 100000.0f), 1.0f);
	bool hit = false;
	for (int tick = 0; tick < 30; ++tick)
	{
		a.StorePositionRotation(); a.UpdatePositionRotation(1.0f / 600.0f);
		b.StorePositionRotation(); b.UpdatePositionRotation(1.0f / 600.0f);
		if (FindVehicleContact(Box(a), Box(b), contact))
		{
			hit = true;
			ResolveVehicleContact(a, b, contact, moveA, moveB);
			a.Translate(moveA); b.Translate(moveB);
		}
	}
	assert(hit && a.GetVelocity().Z < b.GetVelocity().Z);
	assert(Near(a.GetVelocity().Z + b.GetVelocity().Z, 100.0f));
	std::puts("Vehicle collision tests passed");
}
