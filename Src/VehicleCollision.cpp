#include "Pch.h"
#include <cfloat>
#include <cmath>
#include "RigidBody.h"
#include "VehicleCollision.h"

namespace
{
float ProjectionRadius(const VehicleBox& box, Vector3 axis)
{
	return box.HalfSize.X * fabsf(Vector3::Dot(box.Axis[0], axis))
		+ box.HalfSize.Y * fabsf(Vector3::Dot(box.Axis[1], axis))
		+ box.HalfSize.Z * fabsf(Vector3::Dot(box.Axis[2], axis));
}

float HalfSize(const VehicleBox& box, int axis)
{
	return axis == 0 ? box.HalfSize.X : axis == 1 ? box.HalfSize.Y : box.HalfSize.Z;
}

Vector3 ClosestPoint(const VehicleBox& box, Vector3 point)
{
	const Vector3 delta = point - box.Center;
	const float x = fmaxf(-box.HalfSize.X, fminf(box.HalfSize.X, Vector3::Dot(delta, box.Axis[0])));
	const float y = fmaxf(-box.HalfSize.Y, fminf(box.HalfSize.Y, Vector3::Dot(delta, box.Axis[1])));
	const float z = fmaxf(-box.HalfSize.Z, fminf(box.HalfSize.Z, Vector3::Dot(delta, box.Axis[2])));
	return box.Center + box.Axis[0] * x + box.Axis[1] * y + box.Axis[2] * z;
}

int ClipPolygon(const Vector3* input, int count, Vector3* output, Vector3 origin, Vector3 normal, float limit)
{
	if (count == 0) return 0;
	int result = 0;
	Vector3 previous = input[count - 1];
	float previousDistance = Vector3::Dot(previous - origin, normal) - limit;
	for (int i = 0; i < count; ++i)
	{
		const Vector3 current = input[i];
		const float distance = Vector3::Dot(current - origin, normal) - limit;
		if ((previousDistance <= 0.0f) != (distance <= 0.0f))
			output[result++] = previous + (current - previous) * (previousDistance / (previousDistance - distance));
		if (distance <= 0.0f) output[result++] = current;
		previous = current;
		previousDistance = distance;
	}
	return result;
}

Vector3 FaceContact(const VehicleBox& reference, int face, Vector3 normal, const VehicleBox& incident)
{
	int incidentFace = 0;
	for (int i = 1; i < 3; ++i)
		if (fabsf(Vector3::Dot(incident.Axis[i], normal)) > fabsf(Vector3::Dot(incident.Axis[incidentFace], normal)))
			incidentFace = i;
	const float sign = Vector3::Dot(incident.Axis[incidentFace], normal) > 0.0f ? -1.0f : 1.0f;
	const Vector3 center = incident.Center + incident.Axis[incidentFace] * (sign * HalfSize(incident, incidentFace));
	const int u = (incidentFace + 1) % 3, v = (incidentFace + 2) % 3;
	const Vector3 du = incident.Axis[u] * HalfSize(incident, u);
	const Vector3 dv = incident.Axis[v] * HalfSize(incident, v);
	Vector3 polygon[2][16] = { { center + du + dv, center - du + dv, center - du - dv, center + du - dv } };
	int count = 4, buffer = 0;
	for (int i = 0; i < 3; ++i)
	{
		if (i == face) continue;
		for (int side = -1; side <= 1; side += 2)
		{
			count = ClipPolygon(polygon[buffer], count, polygon[1 - buffer], reference.Center,
				reference.Axis[i] * float(side), HalfSize(reference, i));
			buffer = 1 - buffer;
		}
	}
	count = ClipPolygon(polygon[buffer], count, polygon[1 - buffer], reference.Center, normal, HalfSize(reference, face));
	buffer = 1 - buffer;
	if (count == 0) return (ClosestPoint(reference, incident.Center) + ClosestPoint(incident, reference.Center)) * 0.5f;

	// Average the clipped face by area, halfway between the two surfaces.
	Vector3 sum;
	float area = 0.0f;
	for (int i = 1; i + 1 < count; ++i)
	{
		const Vector3 a = polygon[buffer][0], b = polygon[buffer][i], c = polygon[buffer][i + 1];
		const float weight = Vector3::Cross(b - a, c - a).Length();
		sum += (a + b + c) * (weight / 3.0f);
		area += weight;
	}
	Vector3 point;
	if (area > 1e-8f) point = sum / area;
	else
	{
		for (int i = 0; i < count; ++i) point += polygon[buffer][i];
		point /= float(count);
	}
	const float depth = HalfSize(reference, face) - Vector3::Dot(point - reference.Center, normal);
	return point + normal * (depth * 0.5f);
}

void SupportEdge(const VehicleBox& box, int edge, Vector3 direction, Vector3& start, Vector3& end)
{
	Vector3 center = box.Center;
	for (int i = 0; i < 3; ++i)
	{
		if (i == edge) continue;
		const float sign = Vector3::Dot(box.Axis[i], direction) < 0.0f ? -1.0f : 1.0f;
		center += box.Axis[i] * (sign * HalfSize(box, i));
	}
	const Vector3 extent = box.Axis[edge] * HalfSize(box, edge);
	start = center - extent;
	end = center + extent;
}

Vector3 EdgeContact(const VehicleBox& a, int edgeA, const VehicleBox& b, int edgeB, Vector3 normal)
{
	Vector3 p, q, r, s;
	SupportEdge(a, edgeA, normal, p, q);
	SupportEdge(b, edgeB, -normal, r, s);
	const Vector3 d1 = q - p, d2 = s - r, delta = p - r;
	const float aa = Vector3::Dot(d1, d1), bb = Vector3::Dot(d2, d2), ab = Vector3::Dot(d1, d2);
	const float ad = Vector3::Dot(d1, delta), bd = Vector3::Dot(d2, delta);
	const float denominator = aa * bb - ab * ab;
	auto clamp = [](float x) { return fmaxf(0.0f, fminf(1.0f, x)); };
	float t = denominator > 1e-8f ? clamp((ab * bd - ad * bb) / denominator) : 0.0f;
	float u = (ab * t + bd) / bb;
	if (u < 0.0f) { u = 0.0f; t = clamp(-ad / aa); }
	else if (u > 1.0f) { u = 1.0f; t = clamp((ab - ad) / aa); }
	return (p + d1 * t + r + d2 * u) * 0.5f;
}

Vector3 VelocityAt(RigidBody& body, Vector3 point)
{
	return body.GetVelocity() + Vector3::Cross(body.GetAngularVelocityWorld(), point - body.GetPosition());
}

float EffectiveInverseMass(RigidBody& body, Vector3 point, Vector3 direction)
{
	const Vector3 moment = Vector3::Cross(point - body.GetPosition(), direction);
	return 1.0f / body.GetMass() + Vector3::Dot(moment, body.InverseInertiaWorld(moment));
}
}

VehicleBox MakeVehicleBox(RigidBody& body, Vector3 size, Vector3 offset)
{
	Matrix44 matrix = body.GetMatrix();
	VehicleBox box;
	box.Center = Vector3::TransformCoord(matrix, offset);
	box.Axis[0] = matrix.Right();
	box.Axis[1] = matrix.Up();
	box.Axis[2] = matrix.Front();
	box.HalfSize = size * 0.5f;
	return box;
}

float VehicleBoxSeparation(const VehicleBox& a, const VehicleBox& b)
{
	const Vector3 delta = b.Center - a.Center;
	float separation = -FLT_MAX;
	auto inspect = [&](Vector3 axis)
	{
		const float lengthSq = axis.LengthSq();
		if (lengthSq < 1e-6f) return;
		axis /= sqrtf(lengthSq);
		const float gap = fabsf(Vector3::Dot(delta, axis)) - ProjectionRadius(a, axis) - ProjectionRadius(b, axis);
		separation = fmaxf(separation, gap);
	};
	for (int i = 0; i < 3; ++i)
	{
		inspect(a.Axis[i]);
		inspect(b.Axis[i]);
		for (int j = 0; j < 3; ++j) inspect(Vector3::Cross(a.Axis[i], b.Axis[j]));
	}
	return separation;
}

bool FindVehicleContact(const VehicleBox& a, const VehicleBox& b, VehicleContact& contact)
{
	const Vector3 delta = b.Center - a.Center;
	const float radius = a.HalfSize.Length() + b.HalfSize.Length();
	if (delta.LengthSq() >= radius * radius)
		return false;

	float minimumOverlap = FLT_MAX;
	Vector3 normal;
	int featureA = -1, featureB = -1;
	auto testAxis = [&](Vector3 axis, int indexA, int indexB)
	{
		const float lengthSq = axis.LengthSq();
		// Parallel edges do not provide a separating axis.
		if (lengthSq < 1e-6f) return true;
		axis /= sqrtf(lengthSq);
		const float distance = Vector3::Dot(delta, axis);
		const float overlap = ProjectionRadius(a, axis) + ProjectionRadius(b, axis) - fabsf(distance);
		if (overlap <= 0.0f) return false;
		// Prefer face axes when an edge axis is effectively the same.
		if (overlap < minimumOverlap - 1e-4f)
		{
			minimumOverlap = overlap;
			normal = distance < 0.0f ? -axis : axis;
			featureA = indexA;
			featureB = indexB;
		}
		return true;
	};

	for (int i = 0; i < 3; ++i)
		if (!testAxis(a.Axis[i], i, -1) || !testAxis(b.Axis[i], -1, i)) return false;
	for (int i = 0; i < 3; ++i)
		for (int j = 0; j < 3; ++j)
			if (!testAxis(Vector3::Cross(a.Axis[i], b.Axis[j]), i, j)) return false;

	contact.Normal = normal;
	contact.Penetration = minimumOverlap;
	if (featureB < 0) contact.Point = FaceContact(a, featureA, normal, b);
	else if (featureA < 0) contact.Point = FaceContact(b, featureB, -normal, a);
	else contact.Point = EdgeContact(a, featureA, b, featureB, normal);
	return true;
}

void ResolveVehicleContact(RigidBody& a, RigidBody& b, const VehicleContact& contact,
	Vector3& translationA, Vector3& translationB)
{
	translationA = Vector3();
	translationB = Vector3();
	if (a.GetMass() <= 0.0f || b.GetMass() <= 0.0f) return;

	const float invA = 1.0f / a.GetMass();
	const float invB = 1.0f / b.GetMass();
	const Vector3 normal = contact.Normal;
	Vector3 relative = VelocityAt(b, contact.Point) - VelocityAt(a, contact.Point);
	const float normalSpeed = Vector3::Dot(relative, normal);
	if (normalSpeed < 0.0f)
	{
		const float effective = EffectiveInverseMass(a, contact.Point, normal)
			+ EffectiveInverseMass(b, contact.Point, normal);
		const float restitution = normalSpeed < -1.0f ? 0.1f : 0.0f;
		const float magnitude = -(1.0f + restitution) * normalSpeed / effective;
		const Vector3 impulse = normal * magnitude;
		a.AddForceWorld(contact.Point, -impulse, 1.0f);
		b.AddForceWorld(contact.Point, impulse, 1.0f);

		// Limit the tangential impulse by Coulomb friction.
		relative = VelocityAt(b, contact.Point) - VelocityAt(a, contact.Point);
		Vector3 tangent = relative - normal * Vector3::Dot(relative, normal);
		const float tangentLength = tangent.Length();
		if (tangentLength > 1e-5f)
		{
			tangent /= tangentLength;
			const float tangentMass = EffectiveInverseMass(a, contact.Point, tangent)
				+ EffectiveInverseMass(b, contact.Point, tangent);
			const float friction = fminf(tangentLength / tangentMass, 0.45f * magnitude);
			const Vector3 frictionImpulse = tangent * friction;
			a.AddForceWorld(contact.Point, frictionImpulse, 1.0f);
			b.AddForceWorld(contact.Point, -frictionImpulse, 1.0f);
		}
	}

	// Leave a small tolerance and bound correction after deep overlaps.
	const float correction = fminf(0.05f, fmaxf(0.0f, contact.Penetration - 0.005f) * 0.65f);
	translationA = -normal * (correction * invA / (invA + invB));
	translationB = normal * (correction * invB / (invA + invB));
}
