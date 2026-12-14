#include "ParticleSystemComponent.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

#include "GameObject.h"
#include "ParticleCollision.h"
#include "ParticleSystemManager.h"
#include "Scene.h"
#include "TextureCache.h"
#include "TransformComponent.h"

namespace
{
	constexpr float pi = 3.14159265f;
	constexpr float degToRad = pi / 180.f;
	constexpr float previewRestartDelay = 0.5f; // seconds of nothing before a finished preview loops
	constexpr float prewarmStep = 1.f / 30.f;

	float Dot(const DirectX::XMFLOAT2 a, const DirectX::XMFLOAT2 b)
	{
		return a.x * b.x + a.y * b.y;
	}

	float Length(const DirectX::XMFLOAT2 v)
	{
		return std::sqrt(v.x * v.x + v.y * v.y);
	}

	DirectX::XMFLOAT2 Rotate(const DirectX::XMFLOAT2 v, const float c, const float s)
	{
		return { v.x * c - v.y * s, v.x * s + v.y * c };
	}

	void Expand(AABB& box, const DirectX::XMFLOAT2 p, const float r)
	{
		box.min.x = std::min(box.min.x, p.x - r);
		box.min.y = std::min(box.min.y, p.y - r);
		box.max.x = std::max(box.max.x, p.x + r);
		box.max.y = std::max(box.max.y, p.y + r);
	}

	AABB EmptyBox()
	{
		return { { 1e30f, 1e30f }, { -1e30f, -1e30f } };
	}

	bool IsEmptyBox(const AABB& box)
	{
		return box.min.x > box.max.x;
	}

	float CurveMax(const ParticleCurve& curve)
	{
		float result = 0.f;
		for (const auto& key : curve.keys)
		{
			result = std::max(result, std::abs(key.value));
		}
		return result;
	}

	uint32_t NextAutoSeed()
	{
		// different stream for every emitter, also across Restart
		static uint32_t counter = 0x9E3779B9u;
		counter += 0x9E3779B9u;
		uint32_t x = counter ^ 0x85EBCA6Bu;
		x ^= x >> 16;
		x *= 0x7FEB352Du;
		x ^= x >> 15;
		return x != 0 ? x : 1u;
	}

	std::wstring Utf8ToWide(const std::string& text)
	{
		if (text.empty())
		{
			return {};
		}

		const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
		std::wstring wide(static_cast<size_t>(length), L'\0');
		MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), length);
		return wide;
	}
}

ParticleSystemComponent::ParticleSystemComponent(const std::string& inAssetName)
{
	rngState = NextAutoSeed();
	SetAsset(inAssetName);
}

// ---------------------------------------------------------------------------
// asset / playback
// ---------------------------------------------------------------------------

void ParticleSystemComponent::SetAsset(const std::string& inAssetName)
{
	assetName = inAssetName;
	desc = ParticleAssetLibrary::Instance().Get(assetName);
	ResetBursts();
	ApplyCapacity();
}

void ParticleSystemComponent::Play()
{
	if (isPlaying && isPaused)
	{
		isPaused = false;
		return;
	}

	if (isPlaying && isEmitting)
	{
		return;
	}

	StartPlayback();
}

void ParticleSystemComponent::Pause()
{
	if (isPlaying)
	{
		isPaused = true;
	}
}

void ParticleSystemComponent::Stop(const bool clearParticles)
{
	isEmitting = false;
	isPaused = false;

	if (clearParticles)
	{
		Clear();
		isPlaying = false;
	}
}

void ParticleSystemComponent::Clear()
{
	particles.clear();
}

void ParticleSystemComponent::Restart()
{
	Clear();
	isPlaying = false;
	StartPlayback();
}

void ParticleSystemComponent::StartPlayback()
{
	hasStarted = true;
	hasPlayedOnce = true;
	isPlaying = true;
	isPaused = false;
	isEmitting = true;
	previewIdleTime = 0.f;

	if (!desc->autoRandomSeed)
	{
		// fixed seed: the same effect every time it plays
		rngState = desc->randomSeed != 0 ? desc->randomSeed : 1u;
	}

	systemTime = 0.f;
	emitAccumulator = 0.f;
	distanceAccumulator = 0.f;
	delayRemaining = desc->startDelay.Evaluate(Random01());
	ResetBursts();

	if (desc->prewarm && desc->looping)
	{
		Prewarm(stepGravity);
	}
}

void ParticleSystemComponent::ResetBursts()
{
	burstStates.assign(desc->bursts.size(), {});
	for (size_t i = 0; i < desc->bursts.size(); i++)
	{
		burstStates[i].nextTime = desc->bursts[i].time;
	}
}

void ParticleSystemComponent::ApplyCapacity()
{
	const int capacity = std::clamp(desc->maxParticles, 0, ParticleSystemManager::maxParticles);
	if (particles.capacity() < static_cast<size_t>(capacity))
	{
		particles.reserve(static_cast<size_t>(capacity));
	}

	if (particles.size() > static_cast<size_t>(capacity))
	{
		particles.resize(static_cast<size_t>(capacity));
	}
}

void ParticleSystemComponent::Emit(const int count)
{
	EmitAt(count, ReadEmitter().position);
}

void ParticleSystemComponent::EmitAt(const int count, const DirectX::XMFLOAT2 worldPosition)
{
	if (!owner || count <= 0)
	{
		return;
	}

	ApplyCapacity();
	int budget = owner->GetContext().particleSys.GetFreeCount();
	const EmitterFrame frame = ReadEmitter();
	EmitInternal(count, budget, frame, &worldPosition, stepGravity);
}

ParticleSystemComponent* ParticleSystemComponent::SpawnOneShot(Scene& scene, const std::string& inAssetName,
	const DirectX::XMFLOAT2 position, const float rotationRadians)
{
	GameObject* object = scene.Instantiate(ParticleSystemManager::emitterPrefabName, { position.x, position.y, 0.f });
	if (!object)
	{
		return nullptr;
	}

	object->SetName(inAssetName);
	object->GetTransform()->SetRotation({ 0.f, 0.f, rotationRadians });

	auto* system = object->GetComponent<ParticleSystemComponent>();
	if (!system)
	{
		return nullptr;
	}

	system->SetAsset(inAssetName);
	system->SetStopActionOverride(ParticleStopAction::Destroy);
	system->Restart();
	return system;
}

// ---------------------------------------------------------------------------
// emitter frame / space conversion
// ---------------------------------------------------------------------------

ParticleSystemComponent::EmitterFrame ParticleSystemComponent::ReadEmitter() const
{
	EmitterFrame frame{};
	if (owner)
	{
		if (const TransformComponent* transform = owner->GetTransform())
		{
			const DirectX::XMFLOAT3 pos = transform->GetPosition();
			frame.position = { pos.x, pos.y };
			frame.rotation = transform->GetRotation().z;
		}
	}

	frame.cosR = std::cos(frame.rotation);
	frame.sinR = std::sin(frame.rotation);
	return frame;
}

DirectX::XMFLOAT2 ParticleSystemComponent::ToWorld(const DirectX::XMFLOAT2 simPos, const EmitterFrame& frame) const
{
	if (desc->simulationSpace == ParticleSimulationSpace::World)
	{
		return simPos;
	}

	const DirectX::XMFLOAT2 rotated = Rotate(simPos, frame.cosR, frame.sinR);
	return { rotated.x + frame.position.x, rotated.y + frame.position.y };
}

DirectX::XMFLOAT2 ParticleSystemComponent::ToSim(const DirectX::XMFLOAT2 worldPos, const EmitterFrame& frame) const
{
	if (desc->simulationSpace == ParticleSimulationSpace::World)
	{
		return worldPos;
	}

	return Rotate({ worldPos.x - frame.position.x, worldPos.y - frame.position.y }, frame.cosR, -frame.sinR);
}

DirectX::XMFLOAT2 ParticleSystemComponent::DirToWorld(const DirectX::XMFLOAT2 simDir, const EmitterFrame& frame) const
{
	return desc->simulationSpace == ParticleSimulationSpace::World ? simDir : Rotate(simDir, frame.cosR, frame.sinR);
}

DirectX::XMFLOAT2 ParticleSystemComponent::DirToSim(const DirectX::XMFLOAT2 worldDir, const EmitterFrame& frame) const
{
	return desc->simulationSpace == ParticleSimulationSpace::World ? worldDir : Rotate(worldDir, frame.cosR, -frame.sinR);
}

float ParticleSystemComponent::CollisionRadius(const Particle& particle) const
{
	return std::abs(particle.startSize) * 0.5f * desc->radiusScale;
}

// ---------------------------------------------------------------------------
// random
// ---------------------------------------------------------------------------

uint32_t ParticleSystemComponent::NextRandom()
{
	uint32_t x = rngState;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	rngState = x;
	return x;
}

float ParticleSystemComponent::Random01()
{
	return static_cast<float>(NextRandom() >> 8) * (1.f / 16777216.f);
}

// ---------------------------------------------------------------------------
// spawning
// ---------------------------------------------------------------------------

void ParticleSystemComponent::EmitInternal(const int count, int& budget, const EmitterFrame& frame,
	const DirectX::XMFLOAT2* overrideWorldPos, const float gravity)
{
	const size_t capacity = static_cast<size_t>(std::clamp(desc->maxParticles, 0, ParticleSystemManager::maxParticles));

	for (int i = 0; i < count; i++)
	{
		if (budget <= 0 || particles.size() >= capacity)
		{
			return;
		}

		SpawnParticle(frame, frame.position, overrideWorldPos, gravity);
		budget -= 1;
	}
}

void ParticleSystemComponent::SpawnParticle(const EmitterFrame& frame, const DirectX::XMFLOAT2 emitterPosForSpawn,
	const DirectX::XMFLOAT2* overrideWorldPos, const float gravity)
{
	const ParticleSystemDesc& d = *desc;

	// ---- Shape: position and direction in the emitter's local space (+y = up) ----
	DirectX::XMFLOAT2 localPos = { 0.f, 0.f };
	DirectX::XMFLOAT2 localDir = { 0.f, 1.f };

	if (d.shapeEnabled)
	{
		switch (d.shapeType)
		{
		case ParticleShapeType::Point:
			{
				const float angle = Random01() * d.arc * degToRad;
				localDir = { std::cos(angle), std::sin(angle) };
				break;
			}
		case ParticleShapeType::Circle:
			{
				const float angle = Random01() * d.arc * degToRad;
				localDir = { std::cos(angle), std::sin(angle) };
				// thickness 0: edge only, 1: uniform over the disc
				const float r = d.shapeRadius * (1.f - d.radiusThickness * (1.f - std::sqrt(Random01())));
				localPos = { localDir.x * r, localDir.y * r };
				break;
			}
		case ParticleShapeType::Cone:
			{
				// 2D cone: a base line of +-radius, outer points lean out by the full angle (Unity behavior)
				const float u = (Random01() * 2.f - 1.f);
				const float across = u * (1.f - d.radiusThickness * (1.f - std::abs(u))) ;
				localPos = { across * d.shapeRadius, 0.f };
				const float lean = (d.shapeRadius > 0.f ? across : (Random01() * 2.f - 1.f)) * d.coneAngle * degToRad;
				localDir = { std::sin(lean), std::cos(lean) };
				break;
			}
		case ParticleShapeType::Box:
			localPos = { (Random01() - 0.5f) * d.boxSize.x, (Random01() - 0.5f) * d.boxSize.y };
			break;
		case ParticleShapeType::Edge:
			localPos = { (Random01() * 2.f - 1.f) * d.shapeRadius, 0.f };
			break;
		}

		if (d.randomizeDirection > 0.f)
		{
			const float angle = Random01() * 2.f * pi;
			localDir.x += (std::cos(angle) - localDir.x) * d.randomizeDirection;
			localDir.y += (std::sin(angle) - localDir.y) * d.randomizeDirection;
			const float len = Length(localDir);
			localDir = len > 1e-5f ? DirectX::XMFLOAT2{ localDir.x / len, localDir.y / len } : DirectX::XMFLOAT2{ 0.f, 1.f };
		}

		const float shapeRot = d.shapeRotation * degToRad;
		const float sc = std::cos(shapeRot);
		const float ss = std::sin(shapeRot);
		localPos = Rotate(localPos, sc, ss);
		localDir = Rotate(localDir, sc, ss);
		localPos.x += d.shapeOffset.x;
		localPos.y += d.shapeOffset.y;
	}

	// ---- into simulation space ----
	Particle p{};
	DirectX::XMFLOAT2 dirSim;
	if (overrideWorldPos)
	{
		// EmitAt: shape around the given world point, oriented like the emitter
		const DirectX::XMFLOAT2 offsetWorld = Rotate(localPos, frame.cosR, frame.sinR);
		p.position = ToSim({ overrideWorldPos->x + offsetWorld.x, overrideWorldPos->y + offsetWorld.y }, frame);
		dirSim = DirToSim(Rotate(localDir, frame.cosR, frame.sinR), frame);
	}
	else if (d.simulationSpace == ParticleSimulationSpace::Local)
	{
		p.position = localPos;
		dirSim = localDir;
	}
	else
	{
		const DirectX::XMFLOAT2 offsetWorld = Rotate(localPos, frame.cosR, frame.sinR);
		p.position = { emitterPosForSpawn.x + offsetWorld.x, emitterPosForSpawn.y + offsetWorld.y };
		dirSim = Rotate(localDir, frame.cosR, frame.sinR);
	}
	p.prevPosition = p.position;

	// ---- Main ----
	const float speed = d.startSpeed.Evaluate(Random01());
	p.velocity = { dirSim.x * speed, dirSim.y * speed };

	if (d.inheritVelocityEnabled && d.inheritVelocity != 0.f)
	{
		const DirectX::XMFLOAT2 inherited = DirToSim(emitterVelocity, frame);
		p.velocity.x += inherited.x * d.inheritVelocity;
		p.velocity.y += inherited.y * d.inheritVelocity;
	}

	if (d.velocityEnabled)
	{
		// Velocity over Lifetime is given in world axes
		p.extraVelocity = DirToSim({ d.velocityX.Evaluate(Random01()), d.velocityY.Evaluate(Random01()) }, frame);
	}

	p.age = 0.f;
	p.lifetime = std::max(d.startLifetime.Evaluate(Random01()), 0.001f);
	p.startSize = d.startSize.Evaluate(Random01());
	p.rotation = d.startRotation.Evaluate(Random01()) * degToRad;
	p.angularVelocity = d.rotationOverLifetimeEnabled ? d.angularVelocity.Evaluate(Random01()) * degToRad : 0.f;

	if (d.randomStartColor)
	{
		const float t = Random01();
		p.startColor = {
			d.startColor.x + (d.startColor2.x - d.startColor.x) * t,
			d.startColor.y + (d.startColor2.y - d.startColor.y) * t,
			d.startColor.z + (d.startColor2.z - d.startColor.z) * t,
			d.startColor.w + (d.startColor2.w - d.startColor.w) * t
		};
	}
	else
	{
		p.startColor = d.startColor;
	}

	p.gravity = d.gravityModifier.Evaluate(Random01()) * gravity;
	p.seed = Random01();
	p.bounce = d.bounce.Evaluate(Random01());
	p.dampen = std::clamp(d.dampen.Evaluate(Random01()), 0.f, 1.f);
	p.inContact = false;

	particles.push_back(p);
}

void ParticleSystemComponent::ProcessBursts(const float fromTime, const float toTime, int& budget,
	const EmitterFrame& frame, const float gravity)
{
	for (size_t i = 0; i < desc->bursts.size() && i < burstStates.size(); i++)
	{
		const ParticleBurst& burst = desc->bursts[i];
		BurstState& state = burstStates[i];

		while (state.nextTime >= fromTime && state.nextTime <= toTime &&
			(burst.cycles == 0 || state.cyclesDone < burst.cycles))
		{
			if (Random01() <= burst.probability)
			{
				const int count = static_cast<int>(std::round(burst.count.Evaluate(Random01())));
				EmitInternal(count, budget, frame, nullptr, gravity);
			}

			state.cyclesDone += 1;
			state.nextTime += std::max(burst.interval, 0.01f);
		}
	}
}

// ---------------------------------------------------------------------------
// per-frame update (called by ParticleSystemManager)
// ---------------------------------------------------------------------------

void ParticleSystemComponent::Simulate(float deltaTime, const float gravity, int& budget, const bool isPreview)
{
	const ParticleSystemDesc& d = *desc;
	deltaTime *= d.simulationSpeed;
	stepGravity = gravity;

	const EmitterFrame frame = ReadEmitter();
	if (isFirstStep)
	{
		lastEmitterPos = frame.position;
		lastFrame = frame;
		isFirstStep = false;
	}

	if (!hasStarted)
	{
		hasStarted = true;
		if (d.playOnAwake)
		{
			StartPlayback();
		}
	}

	ApplyCapacity();
	if (burstStates.size() != d.bursts.size())
	{
		// bursts were added / removed in the editor
		ResetBursts();
	}

	const DirectX::XMFLOAT2 moved = { frame.position.x - lastEmitterPos.x, frame.position.y - lastEmitterPos.y };
	emitterVelocity = deltaTime > 0.f
		? DirectX::XMFLOAT2{ moved.x / deltaTime, moved.y / deltaTime }
		: DirectX::XMFLOAT2{ 0.f, 0.f };

	// 1. move what is already alive
	if (!isPaused)
	{
		SimulateParticles(deltaTime, frame);
	}

	// 2. emission
	if (isPlaying && !isPaused && deltaTime > 0.f)
	{
		float emitTime = deltaTime;
		if (delayRemaining > 0.f)
		{
			delayRemaining -= deltaTime;
			emitTime = delayRemaining < 0.f ? -delayRemaining : 0.f;
		}

		if (emitTime > 0.f && isEmitting)
		{
			if (d.emissionEnabled)
			{
				emitAccumulator += std::max(d.rateOverTime.Evaluate(Random01()), 0.f) * emitTime;
				distanceAccumulator += std::max(d.rateOverDistance.Evaluate(Random01()), 0.f) * Length(moved);

				const int fromRate = static_cast<int>(emitAccumulator);
				const int fromDistance = static_cast<int>(distanceAccumulator);
				emitAccumulator -= static_cast<float>(fromRate);
				distanceAccumulator -= static_cast<float>(fromDistance);

				// spread the new particles over the frame: each starts where the emitter was
				// at its birth time and is already a little older. Without this a fast
				// emitter leaves clumps instead of a trail.
				const int total = fromRate + fromDistance;
				const size_t capacity = static_cast<size_t>(std::clamp(d.maxParticles, 0, ParticleSystemManager::maxParticles));
				for (int i = 0; i < total && budget > 0 && particles.size() < capacity; i++)
				{
					const float birth = (static_cast<float>(i) + 0.5f) / static_cast<float>(total);
					const DirectX::XMFLOAT2 emitterAtBirth = {
						lastEmitterPos.x + moved.x * birth,
						lastEmitterPos.y + moved.y * birth
					};

					SpawnParticle(frame, emitterAtBirth, nullptr, gravity);
					budget -= 1;

					Particle& p = particles.back();
					const float age = (1.f - birth) * emitTime;
					p.position.x += (p.velocity.x + p.extraVelocity.x) * age;
					p.position.y += (p.velocity.y + p.extraVelocity.y) * age;
					p.rotation += p.angularVelocity * age;
					p.age = age;
				}
			}

			// bursts are part of the Emission module too
			const float fromTime = systemTime;
			const float toTime = systemTime + emitTime;

			if (d.emissionEnabled)
			{
				ProcessBursts(fromTime, std::min(toTime, d.duration), budget, frame, gravity);
			}

			if (toTime >= d.duration)
			{
				if (d.looping)
				{
					systemTime = std::fmod(toTime, d.duration);
					ResetBursts();
					if (d.emissionEnabled)
					{
						ProcessBursts(0.f, systemTime, budget, frame, gravity);
					}
				}
				else
				{
					systemTime = d.duration;
					isEmitting = false;
				}
			}
			else
			{
				systemTime = toTime;
			}
		}
	}

	lastEmitterPos = frame.position;
	lastFrame = frame;

	// 3. area the collision sweeps will cover
	sweepBounds = EmptyBox();
	if (WantsCollision())
	{
		for (const Particle& p : particles)
		{
			if (p.inContact)
			{
				continue;
			}

			const float r = CollisionRadius(p);
			Expand(sweepBounds, ToWorld(p.prevPosition, frame), r);
			Expand(sweepBounds, ToWorld(p.position, frame), r);
		}
	}

	(void)isPreview;
}

void ParticleSystemComponent::SimulateParticles(const float deltaTime, const EmitterFrame& frame)
{
	const ParticleSystemDesc& d = *desc;

	// gravity always points down in the world, even for Local space emitters
	const DirectX::XMFLOAT2 down = DirToSim({ 0.f, -1.f }, frame);
	const float dragFactor = d.limitVelocityEnabled ? 1.f / (1.f + d.drag * deltaTime) : 1.f;
	const float slideFactor = std::max(0.f, 1.f - d.spreadFriction * deltaTime);

	for (Particle& p : particles)
	{
		p.prevPosition = p.position;
		p.age += deltaTime;

		if (p.inContact)
		{
			// stuck to a surface: no gravity, slide along it and slow down
			p.velocity.x *= slideFactor;
			p.velocity.y *= slideFactor;
			p.position.x += p.velocity.x * deltaTime;
			p.position.y += p.velocity.y * deltaTime;
			continue;
		}

		p.velocity.x += down.x * p.gravity * deltaTime;
		p.velocity.y += down.y * p.gravity * deltaTime;

		if (d.limitVelocityEnabled)
		{
			p.velocity.x *= dragFactor;
			p.velocity.y *= dragFactor;

			const float speed = Length(p.velocity);
			if (speed > d.speedLimit && speed > 0.f)
			{
				const float scale = 1.f + (d.speedLimit / speed - 1.f) * d.limitDampen;
				p.velocity.x *= scale;
				p.velocity.y *= scale;
			}
		}

		p.position.x += (p.velocity.x + p.extraVelocity.x) * deltaTime;
		p.position.y += (p.velocity.y + p.extraVelocity.y) * deltaTime;
		p.rotation += p.angularVelocity * deltaTime;
	}
}

bool ParticleSystemComponent::WantsCollision() const
{
	return desc->collisionEnabled && !particles.empty();
}

void ParticleSystemComponent::Collide(const ParticleCollisionWorld& world)
{
	const ParticleSystemDesc& d = *desc;
	if (!d.collisionEnabled || world.IsEmpty())
	{
		return;
	}

	const ParticleCollisionWorld::Filter filter{ d.collidesWith, d.collideWithTriggers };
	const EmitterFrame& frame = lastFrame;

	for (Particle& p : particles)
	{
		if (p.inContact || p.age >= p.lifetime)
		{
			continue;
		}

		const float radius = CollisionRadius(p);
		ParticleCollisionWorld::Hit hit;
		if (!world.Sweep(ToWorld(p.prevPosition, frame), ToWorld(p.position, frame), radius, filter, hit))
		{
			continue;
		}

		const DirectX::XMFLOAT2 n = hit.normal;
		DirectX::XMFLOAT2 velocity = DirToWorld(p.velocity, frame);
		const float normalSpeed = Dot(velocity, n);

		switch (d.collisionMode)
		{
		case ParticleCollisionMode::Kill:
			p.age = p.lifetime;
			break;

		case ParticleCollisionMode::Bounce:
			{
				if (normalSpeed < 0.f)
				{
					// split into normal / tangent, reflect the normal part, damp the tangent part
					const DirectX::XMFLOAT2 tangent = { velocity.x - n.x * normalSpeed, velocity.y - n.y * normalSpeed };
					const float reflected = -normalSpeed * p.bounce;
					velocity = {
						tangent.x * (1.f - p.dampen) + n.x * reflected,
						tangent.y * (1.f - p.dampen) + n.y * reflected
					};
				}

				// a hair off the surface so the next sweep starts outside
				p.position = ToSim({ hit.position.x + n.x * 0.01f, hit.position.y + n.y * 0.01f }, frame);
				p.velocity = DirToSim(velocity, frame);
				p.lifetime -= p.lifetime * d.lifetimeLoss;

				if (Length(velocity) < d.minKillSpeed)
				{
					p.age = p.lifetime;
				}
				break;
			}

		case ParticleCollisionMode::Spread:
			{
				// keep only the motion along the surface; the particle then spreads
				// along it and fades out over contactLifetime
				velocity.x -= n.x * normalSpeed;
				velocity.y -= n.y * normalSpeed;

				p.inContact = true;
				p.contactAge = p.age;
				p.contactNormal = n;
				p.contactPlane = Dot(n, hit.position) - radius; // the surface itself
				p.lifetime = std::min(p.lifetime, p.age + d.contactLifetime);
				p.position = ToSim(hit.position, frame);
				p.velocity = DirToSim(velocity, frame);
				break;
			}
		}
	}
}

void ParticleSystemComponent::FinishStep(const bool isPreview)
{
	std::erase_if(particles, [](const Particle& p) { return p.age >= p.lifetime; });

	// playback ends when nothing is emitted and nothing is left
	if (isPlaying && !isEmitting && particles.empty())
	{
		isPlaying = false;

		const ParticleStopAction action = stopActionOverride.value_or(desc->stopAction);
		if (!isPreview && action == ParticleStopAction::Destroy && owner)
		{
			if (Scene* scene = owner->GetContext().gameScene)
			{
				scene->Destroy(owner);
			}
		}
	}

	// the editor preview loops one-shot effects so they can be tuned
	if (isPreview && !isPlaying)
	{
		previewIdleTime += 1.f / 60.f;
		if (previewIdleTime >= previewRestartDelay)
		{
			Restart();
		}
	}

	// bounds for culling; a conservative extent per particle is enough here
	const ParticleSystemDesc& d = *desc;
	const float sizeScale = d.sizeOverLifetimeEnabled ? CurveMax(d.sizeOverLifetime) : 1.f;
	const float spreadScale = d.collisionEnabled && d.collisionMode == ParticleCollisionMode::Spread
		? 1.f + std::max(d.spreadAmount, 0.f)
		: 1.f;

	renderBounds = EmptyBox();
	for (const Particle& p : particles)
	{
		float stretch = 1.f;
		if (d.renderMode == ParticleRenderMode::Stretched)
		{
			stretch = std::max(1.f, std::abs(d.lengthScale) + Length(p.velocity) * std::abs(d.speedScale));
		}

		// half diagonal of the quad
		const float extent = std::abs(p.startSize) * sizeScale * spreadScale * stretch * 0.75f;
		Expand(renderBounds, ToWorld(p.position, lastFrame), extent);
	}
}

void ParticleSystemComponent::Prewarm(const float gravity)
{
	if (!owner)
	{
		return;
	}

	// run one whole loop without collision so a looping effect starts "full"
	int budget = owner->GetContext().particleSys.GetFreeCount();
	const int steps = static_cast<int>(std::ceil(desc->duration / prewarmStep));
	for (int i = 0; i < steps; i++)
	{
		// Simulate spends the budget itself
		Simulate(prewarmStep / std::max(desc->simulationSpeed, 0.0001f), gravity, budget, true);
		std::erase_if(particles, [](const Particle& p) { return p.age >= p.lifetime; });
	}
}

// ---------------------------------------------------------------------------
// rendering
// ---------------------------------------------------------------------------

void ParticleSystemComponent::AppendInstances(std::vector<ParticleInstance>& out) const
{
	const ParticleSystemDesc& d = *desc;
	const EmitterFrame& frame = lastFrame;

	const int frames = std::max(1, d.tilesX * d.tilesY);
	const float tileW = 1.f / static_cast<float>(std::max(1, d.tilesX));
	const float tileH = 1.f / static_cast<float>(std::max(1, d.tilesY));
	const float shape = d.renderShape == ParticleRenderShape::Circle ? 1.f : 0.f;
	const bool useSpread = d.collisionEnabled && d.collisionMode == ParticleCollisionMode::Spread;

	for (const Particle& p : particles)
	{
		if (out.size() >= ParticleRenderer::maxInstances)
		{
			return;
		}

		const float t = std::clamp(p.age / p.lifetime, 0.f, 1.f);

		// ---- size / color / erosion over lifetime ----
		const float size = p.startSize * (d.sizeOverLifetimeEnabled ? d.sizeOverLifetime.Evaluate(t) : 1.f);

		DirectX::XMFLOAT4 color = p.startColor;
		if (d.colorOverLifetimeEnabled)
		{
			const DirectX::XMFLOAT4 over = d.colorOverLifetime.Evaluate(t);
			color = { color.x * over.x, color.y * over.y, color.z * over.z, color.w * over.w };
		}

		const float erosion = d.erosionEnabled ? std::clamp(d.erosionOverLifetime.Evaluate(t), 0.f, 1.f) : 0.f;

		// ---- basis: rotation + size, or stretched along the velocity ----
		DirectX::XMFLOAT2 axisX;
		DirectX::XMFLOAT2 axisY;
		const DirectX::XMFLOAT2 worldVelocity = DirToWorld({ p.velocity.x + p.extraVelocity.x, p.velocity.y + p.extraVelocity.y }, frame);
		const float speed = Length(worldVelocity);

		if (d.renderMode == ParticleRenderMode::Stretched && speed > 1e-3f)
		{
			const DirectX::XMFLOAT2 dir = { worldVelocity.x / speed, worldVelocity.y / speed };
			const float length = size * (d.lengthScale + speed * d.speedScale);
			axisX = { dir.x * length, dir.y * length };
			axisY = { -dir.y * size, dir.x * size };
		}
		else
		{
			float rotation = p.rotation;
			if (d.simulationSpace == ParticleSimulationSpace::Local)
			{
				rotation += frame.rotation;
			}

			const float c = std::cos(rotation);
			const float s = std::sin(rotation);
			axisX = { c * size, s * size };
			axisY = { -s * size, c * size };
		}

		// ---- contact: spread along the surface, fade out, hide what sank in ----
		DirectX::XMFLOAT4 clipPlane = { 0.f, 0.f, 0.f, 0.f };
		if (p.inContact)
		{
			const float sinceContact = p.age - p.contactAge;
			const float contactSpan = std::max(p.lifetime - p.contactAge, 0.001f);
			color.w *= std::clamp(1.f - sinceContact / contactSpan, 0.f, 1.f);

			if (useSpread)
			{
				// stretch both axes along the surface tangent: a' = a + k * dot(a, t) * t
				const float k = d.spreadAmount * std::clamp(sinceContact / d.spreadTime, 0.f, 1.f);
				const DirectX::XMFLOAT2 tangent = { -p.contactNormal.y, p.contactNormal.x };
				const float dx = Dot(axisX, tangent) * k;
				const float dy = Dot(axisY, tangent) * k;
				axisX = { axisX.x + tangent.x * dx, axisX.y + tangent.y * dx };
				axisY = { axisY.x + tangent.x * dy, axisY.y + tangent.y * dy };
			}

			if (d.contactFadeWidth > 0.f)
			{
				clipPlane = { p.contactNormal.x, p.contactNormal.y, p.contactPlane, d.contactFadeWidth };
			}
		}

		// ---- texture sheet ----
		DirectX::XMFLOAT4 uvRect = { 0.f, 0.f, 1.f, 1.f };
		if (d.textureSheetEnabled && frames > 1)
		{
			int frameIndex;
			if (d.sheetMode == ParticleSheetMode::RandomFrame)
			{
				frameIndex = std::min(static_cast<int>(p.seed * static_cast<float>(frames)), frames - 1);
			}
			else
			{
				frameIndex = static_cast<int>(t * d.sheetCycles * static_cast<float>(frames)) % frames;
				frameIndex = std::clamp(frameIndex, 0, frames - 1);
			}

			const int column = frameIndex % d.tilesX;
			const int row = frameIndex / d.tilesX;
			uvRect = { static_cast<float>(column) * tileW, static_cast<float>(row) * tileH, tileW, tileH };
		}

		const DirectX::XMFLOAT2 position = ToWorld(p.position, frame);

		ParticleInstance instance;
		instance.posAxisX = { position.x, position.y, axisX.x, axisX.y };
		instance.axisYSeed = { axisY.x, axisY.y, p.seed, d.erosionNoiseScale };
		instance.color = color;
		instance.uvRect = uvRect;
		instance.params = { erosion, d.erosionEdge, d.edgeFade, d.additive };
		instance.clipPlane = clipPlane;
		instance.extra = { shape, 0.f, 0.f, 0.f };
		out.push_back(instance);
	}
}

ID3D11ShaderResourceView* ParticleSystemComponent::GetTexture(Renderer& renderer)
{
	if (textureLoaded && loadedTexturePath == desc->texturePath)
	{
		return texture;
	}

	loadedTexturePath = desc->texturePath;
	textureLoaded = true;
	texture = nullptr;

	if (!loadedTexturePath.empty())
	{
		// TextureCache asserts on a missing file; while typing a path in the editor
		// that would fire on every key, so check first and fall back to white
		const std::wstring widePath = Utf8ToWide(loadedTexturePath);
		std::error_code errCode;
		if (std::filesystem::exists(std::filesystem::path(widePath), errCode))
		{
			texture = TextureCache::Load(renderer, widePath);
		}
	}

	if (!texture)
	{
		texture = TextureCache::LoadSolid(renderer, 0xFFFFFFFFu);
	}

	return texture;
}
