#include "ParticleSystemManager.h"

#include <algorithm>
#include <chrono>

#include "ParticleSystemComponent.h"
#include "PhysicsSystem.h"
#include "Renderer.h"

namespace
{
	using Clock = std::chrono::steady_clock;

	float Lap(Clock::time_point& mark)
	{
		const Clock::time_point now = Clock::now();
		const float ms = std::chrono::duration<float, std::milli>(now - mark).count();
		mark = now;
		return ms;
	}

	bool Overlaps(const AABB& box, const ViewRect2D& view)
	{
		return box.min.x <= view.max.x && box.max.x >= view.min.x &&
			box.min.y <= view.max.y && box.max.y >= view.min.y;
	}

	bool SortsBefore(const int layerA, const int orderA, const int layerB, const int orderB)
	{
		return layerA != layerB ? layerA < layerB : orderA < orderB;
	}
}

ParticleSystemManager::ParticleSystemManager(Renderer& inRenderer)
	: renderer(inRenderer)
	, particleRenderer(std::make_unique<ParticleRenderer>(inRenderer))
{
	instances.reserve(maxParticles);
}

ParticleSystemManager::~ParticleSystemManager() = default;

void ParticleSystemManager::Register(ParticleSystemComponent* system)
{
	if (system && std::ranges::find(systems, system) == systems.end())
	{
		systems.push_back(system);
	}
}

void ParticleSystemManager::Unregister(GameObject* object)
{
	std::erase_if(systems, [object](const ParticleSystemComponent* system)
		{
			return system->owner == object;
		});

	// the draw list holds raw pointers until the next PrepareRender
	batches.clear();
	drawOrder.clear();
	nextBatch = 0;
}

int ParticleSystemManager::GetAliveCount() const
{
	int alive = 0;
	for (const ParticleSystemComponent* system : systems)
	{
		alive += system->GetParticleCount();
	}
	return alive;
}

void ParticleSystemManager::Update(const float deltaTime, const PhysicsSystem& physics, const bool gameTicking)
{
	stats.systems = static_cast<int>(systems.size());

	active.clear();
	for (ParticleSystemComponent* system : systems)
	{
		if (gameTicking || system->editorPreview)
		{
			active.push_back(system);
		}
	}

	stats.simulatedSystems = static_cast<int>(active.size());
	if (active.empty())
	{
		stats.alive = GetAliveCount();
		return;
	}

	const bool isPreview = !gameTicking;
	Clock::time_point mark = Clock::now();

	// 1. emit + integrate, sharing one global budget
	int budget = GetFreeCount();
	for (ParticleSystemComponent* system : active)
	{
		system->Simulate(deltaTime, gravity, budget, isPreview);
	}
	stats.simulateMs = Lap(mark);

	// 2. one snapshot of the colliders that any sweep this frame can touch.
	//    Most of the level is skipped here, before any per-particle work.
	AABB region = { { 1e30f, 1e30f }, { -1e30f, -1e30f } };
	bool anyCollision = false;
	for (const ParticleSystemComponent* system : active)
	{
		if (!system->WantsCollision())
		{
			continue;
		}

		const AABB box = system->GetSweepBounds();
		if (box.min.x > box.max.x)
		{
			continue;
		}

		region.min.x = std::min(region.min.x, box.min.x);
		region.min.y = std::min(region.min.y, box.min.y);
		region.max.x = std::max(region.max.x, box.max.x);
		region.max.y = std::max(region.max.y, box.max.y);
		anyCollision = true;
	}

	collisionWorld.ResetCounters();
	if (anyCollision)
	{
		collisionWorld.Build(physics, region);
	}
	else
	{
		collisionWorld.Clear();
	}
	stats.collisionBuildMs = Lap(mark);

	// 3. sweep every particle against the snapshot
	if (anyCollision && !collisionWorld.IsEmpty())
	{
		for (ParticleSystemComponent* system : active)
		{
			system->Collide(collisionWorld);
		}
	}
	stats.collideMs = Lap(mark);
	stats.collision = collisionWorld.GetStats();

	// 4. remove the dead, stop actions (Destroy is deferred by Scene, so this loop is safe)
	for (ParticleSystemComponent* system : active)
	{
		system->FinishStep(isPreview);
	}

	stats.alive = GetAliveCount();
}

void ParticleSystemManager::PrepareRender(const ViewRect2D& view)
{
	const Clock::time_point start = Clock::now();

	instances.clear();
	batches.clear();
	nextBatch = 0;
	stats.culledSystems = 0;

	// stable: emitters with the same layer/order keep their creation order
	drawOrder.assign(systems.begin(), systems.end());
	std::ranges::stable_sort(drawOrder, [](const ParticleSystemComponent* a, const ParticleSystemComponent* b)
		{
			return SortsBefore(static_cast<int>(a->GetRenderLayer()), a->GetSortOrder(),
				static_cast<int>(b->GetRenderLayer()), b->GetSortOrder());
		});

	for (ParticleSystemComponent* system : drawOrder)
	{
		if (system->GetParticleCount() == 0)
		{
			continue;
		}

		if (!Overlaps(system->GetRenderBounds(), view))
		{
			stats.culledSystems += 1;
			continue;
		}

		const UINT first = static_cast<UINT>(instances.size());
		system->AppendInstances(instances);
		const UINT count = static_cast<UINT>(instances.size()) - first;
		if (count == 0)
		{
			continue;
		}

		const int layer = static_cast<int>(system->GetRenderLayer());
		const int order = system->GetSortOrder();
		ID3D11ShaderResourceView* texture = system->GetTexture(renderer);

		// neighbours with the same key and texture become one draw call
		if (!batches.empty())
		{
			Batch& last = batches.back();
			if (last.layer == layer && last.sortOrder == order && last.texture == texture &&
				last.first + last.count == first)
			{
				last.count += count;
				continue;
			}
		}

		batches.push_back({ layer, order, first, count, texture });
	}

	particleRenderer->Upload(renderer, instances);

	stats.drawn = static_cast<int>(instances.size());
	stats.drawCalls = static_cast<int>(batches.size());
	stats.renderBuildMs = std::chrono::duration<float, std::milli>(Clock::now() - start).count();
}

void ParticleSystemManager::DrawBatchesWhile(bool (*shouldDraw)(const Batch&, int, int), const int layer,
	const int sortOrder)
{
	if (nextBatch >= batches.size() || !shouldDraw(batches[nextBatch], layer, sortOrder))
	{
		return;
	}

	particleRenderer->Begin(renderer);
	while (nextBatch < batches.size() && shouldDraw(batches[nextBatch], layer, sortOrder))
	{
		const Batch& batch = batches[nextBatch];
		particleRenderer->Draw(renderer, batch.texture, batch.first, batch.count);
		nextBatch += 1;
	}
	particleRenderer->End(renderer);
}

void ParticleSystemManager::DrawBefore(const RenderLayer layer, const int sortOrder)
{
	DrawBatchesWhile([](const Batch& batch, const int l, const int o)
		{
			return SortsBefore(batch.layer, batch.sortOrder, l, o);
		}, static_cast<int>(layer), sortOrder);
}

void ParticleSystemManager::DrawRemaining()
{
	DrawBatchesWhile([](const Batch&, int, int) { return true; }, 0, 0);
}
