#pragma once
#include <memory>
#include <vector>

#include "ParticleCollision.h"
#include "ParticleRenderer.h"
#include "RenderLayer.h"

class GameObject;
class ParticleSystemComponent;
class PhysicsSystem;
class Renderer;
struct ViewRect2D;

// Owns every ParticleSystemComponent the way PhysicsSystem owns bodies.
//   Update: simulate all emitters -> build one collision snapshot -> collide -> clean up
//   Render: one instance buffer upload per frame, then one instanced draw per emitter,
//           slotted between sprites by RenderLayer / sortOrder
class ParticleSystemManager
{
public:
	// shared by every emitter in the game; also the GPU instance buffer size
	static constexpr int maxParticles = static_cast<int>(ParticleRenderer::maxInstances);

	// prefab used by SpawnOneShot and the editor ("particle_emitter")
	static constexpr const char* emitterPrefabName = "particle_emitter";

	struct Stats
	{
		int systems = 0;
		int simulatedSystems = 0;
		int alive = 0;
		int drawn = 0; // particles sent to the GPU
		int drawCalls = 0;
		int culledSystems = 0;
		float simulateMs = 0.f;
		float collisionBuildMs = 0.f;
		float collideMs = 0.f;
		float renderBuildMs = 0.f;
		ParticleCollisionWorld::Stats collision;
	};

	explicit ParticleSystemManager(Renderer& renderer);
	~ParticleSystemManager();

	ParticleSystemManager(const ParticleSystemManager&) = delete;
	ParticleSystemManager& operator=(const ParticleSystemManager&) = delete;

	void Register(ParticleSystemComponent* system);
	void Unregister(GameObject* object);

	// gameTicking = false (edit mode / editor pause): only emitters with editorPreview run
	void Update(float deltaTime, const PhysicsSystem& physics, bool gameTicking);

	int GetAliveCount() const;

	// pool space left for new particles
	int GetFreeCount() const
	{
		return maxParticles - GetAliveCount();
	}

	// world gravity for gravityModifier = 1, in world units / s^2 (same scale as Rigidbody2D gravity)
	void SetGravity(const float inGravity)
	{
		gravity = inGravity;
	}

	float GetGravity() const
	{
		return gravity;
	}

	// ---- called from RenderSystem ----
	void PrepareRender(const ViewRect2D& view);

	// draws the batches that sort before a sprite at (layer, sortOrder).
	// Particles with the same layer and order as a sprite draw on top of it.
	void DrawBefore(RenderLayer layer, int sortOrder);
	void DrawRemaining();

	const Stats& GetStats() const
	{
		return stats;
	}

	const std::vector<ParticleSystemComponent*>& GetSystems() const
	{
		return systems;
	}

private:
	struct Batch
	{
		int layer;
		int sortOrder;
		UINT first;
		UINT count;
		ID3D11ShaderResourceView* texture;
	};

	void DrawBatchesWhile(bool (*shouldDraw)(const Batch&, int, int), int layer, int sortOrder);

private:
	Renderer& renderer;
	std::unique_ptr<ParticleRenderer> particleRenderer;
	ParticleCollisionWorld collisionWorld;

	std::vector<ParticleSystemComponent*> systems;
	std::vector<ParticleSystemComponent*> active; // reused per frame
	std::vector<ParticleSystemComponent*> drawOrder; // reused per frame

	std::vector<ParticleInstance> instances;
	std::vector<Batch> batches;
	size_t nextBatch = 0;

	float gravity = 800.f;
	Stats stats;
};
