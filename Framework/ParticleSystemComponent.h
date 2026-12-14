#pragma once
#include <DirectXMath.h>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Collider2D.h"
#include "IComponent.h"
#include "ParticleRenderer.h"
#include "ParticleSystemDesc.h"

class ParticleCollisionWorld;
class Scene;
struct ID3D11ShaderResourceView;

// Runtime side of one emitter. The settings live in a shared ParticleSystemDesc
// (assets/particles/<asset>.json); this only keeps the live particles and timers.
//
//   auto& ps = object.AddComponent<ParticleSystemComponent>("dust");
//   ps.Emit(8);                 // e.g. on landing
//   ps.Play(); ps.Stop();       // looping effects
//   ParticleSystemComponent::SpawnOneShot(scene, "spark", pos); // fire and forget
//
// Particles are pooled per emitter (vector reserved to maxParticles) and the whole
// game shares ParticleSystemManager::maxParticles (4096), which is also the size of
// the GPU instance buffer.
class ParticleSystemComponent : public IComponent
{
public:
	explicit ParticleSystemComponent(const std::string& assetName = "");

	// ---- asset ----
	void SetAsset(const std::string& assetName);

	const std::string& GetAssetName() const
	{
		return assetName;
	}

	ParticleSystemDesc& GetDesc()
	{
		return *desc;
	}

	const ParticleSystemDesc& GetDesc() const
	{
		return *desc;
	}

	// ---- playback (same meaning as Unity) ----
	void Play(); // starts, or resumes from Pause
	void Pause();
	void Stop(bool clearParticles = false); // stops emitting; live particles finish unless cleared
	void Clear();
	void Restart(); // Clear + Play from time 0

	// spawns particles right now, even while stopped (uses the Shape module)
	void Emit(int count);

	// same, but from this world position instead of the emitter's
	void EmitAt(int count, DirectX::XMFLOAT2 worldPosition);

	bool IsPlaying() const
	{
		return isPlaying;
	}

	bool IsPaused() const
	{
		return isPaused;
	}

	bool IsEmitting() const
	{
		return isPlaying && !isPaused && isEmitting;
	}

	// emitting or still has particles
	bool IsAlive() const
	{
		return IsEmitting() || !particles.empty();
	}

	int GetParticleCount() const
	{
		return static_cast<int>(particles.size());
	}

	// seconds into the current loop
	float GetTime() const
	{
		return systemTime;
	}

	void SetStopActionOverride(const std::optional<ParticleStopAction> action)
	{
		stopActionOverride = action;
	}

	// creates a "particle_emitter" object at pos with this asset, plays it once and
	// destroys it when the last particle dies
	static ParticleSystemComponent* SpawnOneShot(Scene& scene, const std::string& assetName,
		DirectX::XMFLOAT2 position, float rotationRadians = 0.f);

	// ---- editor ----
	// simulates while the game is stopped (edit mode / pause), like Unity's scene view preview
	bool editorPreview = false;

	// ---- called by ParticleSystemManager ----
	// spawn + integrate; budget is the global pool space left (decremented per spawn)
	void Simulate(float deltaTime, float gravity, int& budget, bool isPreview);

	bool WantsCollision() const;

	// area this frame's sweeps cover, in world space
	AABB GetSweepBounds() const
	{
		return sweepBounds;
	}

	void Collide(const ParticleCollisionWorld& world);

	// removes dead particles, handles the stop action
	void FinishStep(bool isPreview);

	// world-space bounds of what will be drawn
	AABB GetRenderBounds() const
	{
		return renderBounds;
	}

	void AppendInstances(std::vector<ParticleInstance>& out) const;

	ID3D11ShaderResourceView* GetTexture(Renderer& renderer);

	// order the manager draws in, relative to sprites
	RenderLayer GetRenderLayer() const
	{
		return desc->renderLayer;
	}

	int GetSortOrder() const
	{
		return desc->sortOrder;
	}

private:
	struct Particle
	{
		DirectX::XMFLOAT2 position; // in the simulation space
		DirectX::XMFLOAT2 prevPosition;
		DirectX::XMFLOAT2 velocity;
		DirectX::XMFLOAT2 extraVelocity; // Velocity over Lifetime, not accumulated (Unity behavior)
		float age;
		float lifetime;
		float startSize;
		float rotation; // radians
		float angularVelocity; // radians per second
		DirectX::XMFLOAT4 startColor;
		float gravity; // gravityModifier * manager gravity, per particle
		float seed; // 0..1, erosion noise / random frame
		float bounce;
		float dampen;

		// Spread mode: stuck to a surface
		bool inContact;
		float contactAge;
		DirectX::XMFLOAT2 contactNormal; // world space, out of the collider
		float contactPlane; // dot(normal, surfacePoint), world space
	};

	struct BurstState
	{
		int cyclesDone = 0;
		float nextTime = 0.f;
	};

	// emitter transform, read once per step
	struct EmitterFrame
	{
		DirectX::XMFLOAT2 position;
		float rotation;
		float cosR;
		float sinR;
	};

	EmitterFrame ReadEmitter() const;

	void StartPlayback();
	void ResetBursts();
	void EmitInternal(int count, int& budget, const EmitterFrame& frame, const DirectX::XMFLOAT2* overrideWorldPos,
		float gravity);
	void SpawnParticle(const EmitterFrame& frame, DirectX::XMFLOAT2 emitterPosForSpawn,
		const DirectX::XMFLOAT2* overrideWorldPos, float gravity);
	void ProcessBursts(float fromTime, float toTime, int& budget, const EmitterFrame& frame, float gravity);
	void SimulateParticles(float deltaTime, const EmitterFrame& frame);
	void Prewarm(float gravity);

	DirectX::XMFLOAT2 ToWorld(DirectX::XMFLOAT2 simPos, const EmitterFrame& frame) const;
	DirectX::XMFLOAT2 ToSim(DirectX::XMFLOAT2 worldPos, const EmitterFrame& frame) const;
	DirectX::XMFLOAT2 DirToWorld(DirectX::XMFLOAT2 simDir, const EmitterFrame& frame) const;
	DirectX::XMFLOAT2 DirToSim(DirectX::XMFLOAT2 worldDir, const EmitterFrame& frame) const;

	float CollisionRadius(const Particle& particle) const;

	// xorshift, one stream per emitter
	float Random01();
	uint32_t NextRandom();

	void ApplyCapacity();

private:
	std::string assetName;
	std::shared_ptr<ParticleSystemDesc> desc;

	std::vector<Particle> particles;
	std::vector<BurstState> burstStates;

	bool hasStarted = false; // playOnAwake handled
	bool isPlaying = false;
	bool isPaused = false;
	bool isEmitting = false;
	bool hasPlayedOnce = false; // for the Destroy stop action
	bool isFirstStep = true;

	float systemTime = 0.f; // seconds into the current loop
	float delayRemaining = 0.f;
	float emitAccumulator = 0.f;
	float distanceAccumulator = 0.f;
	float previewIdleTime = 0.f;

	DirectX::XMFLOAT2 lastEmitterPos = { 0.f, 0.f };
	DirectX::XMFLOAT2 emitterVelocity = { 0.f, 0.f };
	EmitterFrame lastFrame = {};

	std::optional<ParticleStopAction> stopActionOverride;

	uint32_t rngState = 1;

	AABB sweepBounds = {};
	AABB renderBounds = {};
	float stepGravity = 0.f; // for Emit() between steps

	// cached texture
	std::string loadedTexturePath;
	ID3D11ShaderResourceView* texture = nullptr;
	bool textureLoaded = false;
};
