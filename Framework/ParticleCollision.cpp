#include "ParticleCollision.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace
{
	float Dot(const DirectX::XMFLOAT2 a, const DirectX::XMFLOAT2 b)
	{
		return a.x * b.x + a.y * b.y;
	}
}

void ParticleCollisionWorld::Clear()
{
	shapes.clear();
	gridW = 0;
	gridH = 0;
	stats.shapes = 0;
	stats.cells = 0;
}

void ParticleCollisionWorld::Build(const PhysicsSystem& physics, const AABB& region)
{
	Clear();

	snapshot.clear();
	physics.QueryColliders(region, snapshot);

	for (const PhysicsSystem::ColliderSnapshot& collider : snapshot)
	{
		const float c = std::cos(collider.obb.rotation);
		const float s = std::sin(collider.obb.rotation);

		shapes.push_back({
			.center = collider.obb.center,
			.halfExtents = collider.obb.halfExtents,
			.axisX = { c, s },
			.axisY = { -s, c },
			.aabb = collider.aabb,
			.tagBit = 1u << static_cast<uint32_t>(collider.tag),
			.isTrigger = collider.isTrigger,
			.isOneWay = collider.tag == ObjectTag::ONE_WAY_PLATFORM
			});
	}

	stats.shapes = static_cast<int>(shapes.size());
	if (shapes.empty())
	{
		return;
	}

	// grid covers the region only; grow the cells if the region is huge
	// so the cell array stays small
	const float width = std::max(region.max.x - region.min.x, 1.f);
	const float height = std::max(region.max.y - region.min.y, 1.f);

	cellSize = baseCellSize;
	while ((width / cellSize + 1.f) * (height / cellSize + 1.f) > static_cast<float>(maxCells))
	{
		cellSize *= 2.f;
	}

	gridOrigin = region.min;
	gridW = static_cast<int>(width / cellSize) + 1;
	gridH = static_cast<int>(height / cellSize) + 1;
	const size_t cellCount = static_cast<size_t>(gridW) * static_cast<size_t>(gridH);
	stats.cells = static_cast<int>(cellCount);

	// counting sort: count, prefix sum, fill
	cellStart.assign(cellCount + 1, 0);
	for (const Shape& shape : shapes)
	{
		for (int y = CellY(shape.aabb.min.y); y <= CellY(shape.aabb.max.y); y++)
		{
			for (int x = CellX(shape.aabb.min.x); x <= CellX(shape.aabb.max.x); x++)
			{
				cellStart[static_cast<size_t>(y) * gridW + x + 1] += 1;
			}
		}
	}

	for (size_t i = 1; i <= cellCount; i++)
	{
		cellStart[i] += cellStart[i - 1];
	}

	cellItems.resize(cellStart[cellCount]);
	std::vector<uint32_t> cursor(cellStart.begin(), cellStart.end() - 1);
	for (uint32_t index = 0; index < static_cast<uint32_t>(shapes.size()); index++)
	{
		const Shape& shape = shapes[index];
		for (int y = CellY(shape.aabb.min.y); y <= CellY(shape.aabb.max.y); y++)
		{
			for (int x = CellX(shape.aabb.min.x); x <= CellX(shape.aabb.max.x); x++)
			{
				cellItems[cursor[static_cast<size_t>(y) * gridW + x]++] = index;
			}
		}
	}

	testedStamp.assign(shapes.size(), 0);
	currentStamp = 0;
}

int ParticleCollisionWorld::CellX(const float x) const
{
	return std::clamp(static_cast<int>(std::floor((x - gridOrigin.x) / cellSize)), 0, gridW - 1);
}

int ParticleCollisionWorld::CellY(const float y) const
{
	return std::clamp(static_cast<int>(std::floor((y - gridOrigin.y) / cellSize)), 0, gridH - 1);
}

bool ParticleCollisionWorld::Sweep(const DirectX::XMFLOAT2 start, const DirectX::XMFLOAT2 end, const float radius,
	const Filter& filter, Hit& outHit) const
{
	if (shapes.empty())
	{
		return false;
	}

	stats.sweeps += 1;

	// a new stamp per sweep; on wrap-around clear the stamps once
	currentStamp += 1;
	if (currentStamp == 0)
	{
		std::ranges::fill(testedStamp, 0u);
		currentStamp = 1;
	}

	const int minX = CellX(std::min(start.x, end.x) - radius);
	const int maxX = CellX(std::max(start.x, end.x) + radius);
	const int minY = CellY(std::min(start.y, end.y) - radius);
	const int maxY = CellY(std::max(start.y, end.y) + radius);

	bool found = false;
	Hit best;
	best.time = std::numeric_limits<float>::max();

	for (int y = minY; y <= maxY; y++)
	{
		for (int x = minX; x <= maxX; x++)
		{
			const size_t cell = static_cast<size_t>(y) * gridW + x;
			for (uint32_t i = cellStart[cell]; i < cellStart[cell + 1]; i++)
			{
				const uint32_t index = cellItems[i];
				if (testedStamp[index] == currentStamp)
				{
					continue;
				}
				testedStamp[index] = currentStamp;

				const Shape& shape = shapes[index];
				if ((shape.tagBit & filter.tagMask) == 0 || (shape.isTrigger && !filter.collideWithTriggers))
				{
					continue;
				}

				stats.shapeTests += 1;

				Hit hit;
				if (TestShape(shape, start, end, radius, hit) && hit.time < best.time)
				{
					best = hit;
					found = true;
				}
			}
		}
	}

	if (found)
	{
		stats.hits += 1;
		outHit = best;
	}
	return found;
}

bool ParticleCollisionWorld::TestShape(const Shape& shape, const DirectX::XMFLOAT2 start, const DirectX::XMFLOAT2 end,
	const float radius, Hit& outHit) const
{
	// work in the collider's local space, where it is an axis aligned box.
	// The circle is approximated by growing the box by the radius (fine at particle sizes).
	const DirectX::XMFLOAT2 rel0 = { start.x - shape.center.x, start.y - shape.center.y };
	const DirectX::XMFLOAT2 rel1 = { end.x - shape.center.x, end.y - shape.center.y };

	const float p0[2] = { Dot(rel0, shape.axisX), Dot(rel0, shape.axisY) };
	const float p1[2] = { Dot(rel1, shape.axisX), Dot(rel1, shape.axisY) };
	const float half[2] = { shape.halfExtents.x + radius, shape.halfExtents.y + radius };

	const auto toWorld = [&](const float lx, const float ly) -> DirectX::XMFLOAT2
		{
			return {
				shape.axisX.x * lx + shape.axisY.x * ly,
				shape.axisX.y * lx + shape.axisY.y * ly
			};
		};

	const bool startInside = std::abs(p0[0]) < half[0] && std::abs(p0[1]) < half[1];

	if (startInside)
	{
		// one-way platforms never push out: a particle inside one came from below
		if (shape.isOneWay)
		{
			return false;
		}

		// already overlapping (spawned inside, or the collider moved into it): push out
		// along the axis that needs the smallest move
		const float penX = half[0] - std::abs(p0[0]);
		const float penY = half[1] - std::abs(p0[1]);

		DirectX::XMFLOAT2 localNormal;
		float localPos[2] = { p0[0], p0[1] };
		if (penX < penY)
		{
			localNormal = { p0[0] >= 0.f ? 1.f : -1.f, 0.f };
			localPos[0] = localNormal.x * half[0];
		}
		else
		{
			localNormal = { 0.f, p0[1] >= 0.f ? 1.f : -1.f };
			localPos[1] = localNormal.y * half[1];
		}

		outHit.normal = toWorld(localNormal.x, localNormal.y);
		const DirectX::XMFLOAT2 offset = toWorld(localPos[0], localPos[1]);
		outHit.position = { shape.center.x + offset.x, shape.center.y + offset.y };
		outHit.time = 0.f;
		return true;
	}

	// slab test of the segment against the grown box.
	// tEnter = last slab entered, tExit = first slab left; the segment hits when it is
	// inside every slab at once somewhere in 0..1
	float tEnter = -std::numeric_limits<float>::max();
	float tExit = std::numeric_limits<float>::max();
	int enterAxis = -1;
	float enterSign = 0.f;

	for (int axis = 0; axis < 2; axis++)
	{
		const float delta = p1[axis] - p0[axis];
		if (std::abs(delta) < 1e-6f)
		{
			// moving parallel to this slab: must already be strictly inside it
			// (sliding along a face is not a hit)
			if (std::abs(p0[axis]) >= half[axis])
			{
				return false;
			}
			continue;
		}

		float tNear = (-half[axis] - p0[axis]) / delta;
		float tFar = (half[axis] - p0[axis]) / delta;
		float sign = -1.f; // entering through the negative face
		if (tNear > tFar)
		{
			std::swap(tNear, tFar);
			sign = 1.f;
		}

		if (tNear > tEnter)
		{
			tEnter = tNear;
			enterAxis = axis;
			enterSign = sign;
		}
		tExit = std::min(tExit, tFar);
	}

	// start is outside the box (checked above), so the entry is at t >= 0
	if (enterAxis < 0 || tEnter > tExit || tEnter < 0.f || tEnter > 1.f)
	{
		return false;
	}

	const DirectX::XMFLOAT2 localNormal = enterAxis == 0
		? DirectX::XMFLOAT2{ enterSign, 0.f }
		: DirectX::XMFLOAT2{ 0.f, enterSign };

	// one-way: only the top face, and only while moving down through it
	if (shape.isOneWay && !(enterAxis == 1 && enterSign > 0.f))
	{
		return false;
	}

	outHit.normal = toWorld(localNormal.x, localNormal.y);
	outHit.time = tEnter;
	outHit.position = {
		start.x + (end.x - start.x) * tEnter,
		start.y + (end.y - start.y) * tEnter
	};
	return true;
}
