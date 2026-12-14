#pragma once
#include <DirectXMath.h>
#include <cstdint>
#include <vector>

#include "Collider2D.h"
#include "PhysicsSystem.h"

// Collision for particles, one-way: particles react to colliders, colliders never
// react to particles. Particles are NOT physics bodies (no Rigidbody2D / Collider2D),
// they are just swept circles tested against a per-frame snapshot of the colliders.
//
// Per frame:
//   1. ParticleSystemManager collects the area every colliding particle can reach this frame
//   2. Build() copies only the colliders in that area out of PhysicsSystem (usually a handful)
//   3. those colliders are bucketed into a flat uniform grid (counting sort, no hashing,
//      no allocation once the vectors have grown)
//   4. each particle sweeps from its previous to its new position and only tests the
//      colliders in the cells its sweep touches
class ParticleCollisionWorld
{
public:
	struct Hit
	{
		DirectX::XMFLOAT2 normal = { 0.f, 1.f }; // points out of the collider
		DirectX::XMFLOAT2 position = { 0.f, 0.f }; // particle center at the moment of contact
		float time = 0.f; // 0..1 along the sweep, 0 for an overlap that was already there
	};

	struct Filter
	{
		uint32_t tagMask = 0xFFFFFFFFu; // bit per ObjectTag
		bool collideWithTriggers = false;
	};

	struct Stats
	{
		int shapes = 0;
		int cells = 0;
		int sweeps = 0;
		int shapeTests = 0;
		int hits = 0;
	};

	void Clear();

	// gathers colliders overlapping region and builds the grid
	void Build(const PhysicsSystem& physics, const AABB& region);

	bool IsEmpty() const
	{
		return shapes.empty();
	}

	// circle of radius moving from start to end. Returns the earliest contact, if any.
	// Already overlapping a collider at start counts as a hit at time 0 and pushes the
	// circle out along the shallowest axis.
	bool Sweep(DirectX::XMFLOAT2 start, DirectX::XMFLOAT2 end, float radius, const Filter& filter, Hit& outHit) const;

	const Stats& GetStats() const
	{
		return stats;
	}

	void ResetCounters()
	{
		stats.sweeps = 0;
		stats.shapeTests = 0;
		stats.hits = 0;
	}

private:
	struct Shape
	{
		DirectX::XMFLOAT2 center;
		DirectX::XMFLOAT2 halfExtents;
		DirectX::XMFLOAT2 axisX; // unit, collider local +x in world
		DirectX::XMFLOAT2 axisY; // unit, collider local +y in world
		AABB aabb;
		uint32_t tagBit;
		bool isTrigger;
		bool isOneWay; // ONE_WAY_PLATFORM: only blocks from above while falling
	};

	bool TestShape(const Shape& shape, DirectX::XMFLOAT2 start, DirectX::XMFLOAT2 end, float radius, Hit& outHit) const;

	int CellX(float x) const;
	int CellY(float y) const;

private:
	std::vector<PhysicsSystem::ColliderSnapshot> snapshot; // reused every frame
	std::vector<Shape> shapes;

	// grid in CSR form: shapes of cell i are cellItems[cellStart[i] .. cellStart[i + 1])
	DirectX::XMFLOAT2 gridOrigin = { 0.f, 0.f };
	float cellSize = 64.f;
	int gridW = 0;
	int gridH = 0;
	std::vector<uint32_t> cellStart;
	std::vector<uint32_t> cellItems;

	// one stamp per shape so a shape spanning several cells is tested once per sweep
	mutable std::vector<uint32_t> testedStamp;
	mutable uint32_t currentStamp = 0;

	mutable Stats stats;

	static constexpr float baseCellSize = 64.f; // same as PhysicsSystem
	static constexpr int maxCells = 16384;
};
