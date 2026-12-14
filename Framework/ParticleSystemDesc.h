#pragma once
#include <DirectXMath.h>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "ObjectTags.h"
#include "RenderLayer.h"

// Data side of the particle system.
// Everything a designer can tweak lives in ParticleSystemDesc and is saved as
// assets/particles/<name>.json. The component only holds runtime state, so every
// emitter that uses the same asset changes together when the asset is edited.
// Module layout follows Unity's ParticleSystem (Main / Emission / Shape / ...).

// Unity's MinMaxCurve in "Constant" / "Random Between Two Constants" mode
struct MinMaxFloat
{
	float min = 0.f;
	float max = 0.f;
	bool isRandom = false;

	MinMaxFloat() = default;

	MinMaxFloat(const float value) : min(value), max(value)
	{
	}

	MinMaxFloat(const float inMin, const float inMax) : min(inMin), max(inMax), isRandom(true)
	{
	}

	// t is a 0..1 random number
	float Evaluate(const float t) const
	{
		return isRandom ? min + (max - min) * t : min;
	}
};

// piecewise linear curve over normalized lifetime (0..1)
struct ParticleCurve
{
	struct Key
	{
		float time = 0.f;
		float value = 0.f;
	};

	static constexpr int maxKeys = 8;

	std::vector<Key> keys = { { 0.f, 1.f }, { 1.f, 1.f } };

	float Evaluate(float t) const;

	// keeps keys sorted and inside 0..1, call after editing
	void Normalize();

	static ParticleCurve Constant(float value);
	static ParticleCurve Linear(float from, float to);
};

// color + alpha over normalized lifetime
struct ParticleGradient
{
	struct Key
	{
		float time = 0.f;
		DirectX::XMFLOAT4 color = { 1.f, 1.f, 1.f, 1.f };
	};

	static constexpr int maxKeys = 8;

	std::vector<Key> keys = { { 0.f, { 1.f, 1.f, 1.f, 1.f } }, { 1.f, { 1.f, 1.f, 1.f, 1.f } } };

	DirectX::XMFLOAT4 Evaluate(float t) const;
	void Normalize();
};

enum class ParticleSimulationSpace : uint8_t
{
	Local, // particles follow the emitter
	World // particles stay where they were born
};

enum class ParticleStopAction : uint8_t
{
	None,
	Destroy // destroy the GameObject once every particle is gone (one-shot effects)
};

enum class ParticleShapeType : uint8_t
{
	Point,
	Circle,
	Cone,
	Box,
	Edge
};

enum class ParticleCollisionMode : uint8_t
{
	Bounce, // sparks: reflect off the surface
	Spread, // dust: stop on the surface, spread along it and fade out
	Kill // die on contact
};

enum class ParticleRenderShape : uint8_t
{
	Quad,
	Circle
};

enum class ParticleRenderMode : uint8_t
{
	Billboard, // uses the particle's own rotation
	Stretched // stretched along the velocity (sparks, rain)
};

enum class ParticleSheetMode : uint8_t
{
	OverLifetime, // play the frames across the particle's life
	RandomFrame // pick one frame per particle
};

struct ParticleBurst
{
	float time = 0.f;
	MinMaxFloat count = 10.f;
	int cycles = 1; // 0 = repeat forever
	float interval = 0.1f;
	float probability = 1.f;
};

struct ParticleSystemDesc
{
	// ---- Main ----
	float duration = 1.f;
	bool looping = true;
	bool prewarm = false;
	MinMaxFloat startDelay = 0.f;
	MinMaxFloat startLifetime = 1.f;
	MinMaxFloat startSpeed = 100.f; // world units per second
	MinMaxFloat startSize = 16.f; // world units
	MinMaxFloat startRotation = 0.f; // degrees
	DirectX::XMFLOAT4 startColor = { 1.f, 1.f, 1.f, 1.f };
	DirectX::XMFLOAT4 startColor2 = { 1.f, 1.f, 1.f, 1.f };
	bool randomStartColor = false; // random between startColor and startColor2
	MinMaxFloat gravityModifier = 0.f; // multiplies ParticleSystemManager's gravity
	ParticleSimulationSpace simulationSpace = ParticleSimulationSpace::World;
	float simulationSpeed = 1.f;
	bool playOnAwake = true;
	int maxParticles = 1000; // clamped to ParticleSystemManager::maxParticles
	ParticleStopAction stopAction = ParticleStopAction::None;
	bool autoRandomSeed = true;
	uint32_t randomSeed = 0;

	// ---- Emission ----
	bool emissionEnabled = true;
	MinMaxFloat rateOverTime = 10.f;
	MinMaxFloat rateOverDistance = 0.f;
	std::vector<ParticleBurst> bursts;

	// ---- Shape ----
	bool shapeEnabled = true;
	ParticleShapeType shapeType = ParticleShapeType::Cone;
	float shapeRadius = 8.f; // Circle / Cone / Edge half length
	float radiusThickness = 1.f; // 0 = emit from the edge only, 1 = whole area
	float coneAngle = 25.f; // degrees, half angle
	float arc = 360.f; // Circle / Point
	DirectX::XMFLOAT2 boxSize = { 32.f, 32.f };
	float shapeRotation = 0.f; // degrees, added to the emitter's rotation
	DirectX::XMFLOAT2 shapeOffset = { 0.f, 0.f };
	float randomizeDirection = 0.f; // 0..1

	// ---- Inherit Velocity ----
	bool inheritVelocityEnabled = false;
	float inheritVelocity = 0.f; // fraction of the emitter's movement

	// ---- Velocity over Lifetime ----
	bool velocityEnabled = false;
	MinMaxFloat velocityX = 0.f;
	MinMaxFloat velocityY = 0.f;

	// ---- Limit Velocity over Lifetime ----
	bool limitVelocityEnabled = false;
	float speedLimit = 1000.f;
	float limitDampen = 0.5f; // 0..1, how much of the excess is removed per step
	float drag = 0.f; // linear drag per second

	// ---- Color over Lifetime ----
	bool colorOverLifetimeEnabled = false;
	ParticleGradient colorOverLifetime;

	// ---- Size over Lifetime ----
	bool sizeOverLifetimeEnabled = false;
	ParticleCurve sizeOverLifetime = ParticleCurve::Linear(1.f, 0.f);

	// ---- Rotation over Lifetime ----
	bool rotationOverLifetimeEnabled = false;
	MinMaxFloat angularVelocity = 0.f; // degrees per second

	// ---- Erosion over Lifetime (Unity uses a custom shader for this) ----
	bool erosionEnabled = false;
	ParticleCurve erosionOverLifetime = ParticleCurve::Linear(0.f, 1.f);
	float erosionEdge = 0.15f; // softness of the eroded edge
	float erosionNoiseScale = 3.f;

	// ---- Collision ----
	bool collisionEnabled = false;
	ParticleCollisionMode collisionMode = ParticleCollisionMode::Bounce;
	uint32_t collidesWith = 0xFFFFFFFFu; // bit per ObjectTag
	bool collideWithTriggers = false;
	float radiusScale = 0.5f; // collision radius = size * 0.5 * radiusScale
	MinMaxFloat bounce = 0.5f; // Bounce: restitution
	MinMaxFloat dampen = 0.2f; // Bounce: tangent speed lost per hit (friction)
	float lifetimeLoss = 0.f; // fraction of the lifetime lost per hit
	float minKillSpeed = 0.f; // dies when slower than this after a hit
	float spreadAmount = 1.f; // Spread: extra length along the surface (1 = twice as long)
	float spreadTime = 0.25f; // Spread: seconds to reach full spread
	float spreadFriction = 4.f; // Spread: sliding slows down by this per second
	float contactLifetime = 0.4f; // Spread: seconds to fade out after touching
	float contactFadeWidth = 4.f; // fades the part that sinks into the surface, 0 = off

	// ---- Texture Sheet Animation ----
	bool textureSheetEnabled = false;
	int tilesX = 1;
	int tilesY = 1;
	ParticleSheetMode sheetMode = ParticleSheetMode::OverLifetime;
	float sheetCycles = 1.f;

	// ---- Renderer ----
	std::string texturePath; // relative to the exe like other assets, empty = white
	ParticleRenderShape renderShape = ParticleRenderShape::Quad;
	ParticleRenderMode renderMode = ParticleRenderMode::Billboard;
	float edgeFade = 0.f; // 0 = hard edges, 1 = fades all the way to the center (corners reach 0)
	float additive = 0.f; // 0 = alpha blended, 1 = additive (premultiplied lets both share one blend state)
	float lengthScale = 1.f; // Stretched
	float speedScale = 0.02f; // Stretched
	RenderLayer renderLayer = RenderLayer::Default;
	int sortOrder = 0;

	bool CollidesWithTag(const ObjectTag tag) const
	{
		return (collidesWith >> static_cast<uint32_t>(tag)) & 1u;
	}
};

// Loads / saves particle assets and shares one desc per name.
class ParticleAssetLibrary
{
public:
	static ParticleAssetLibrary& Instance()
	{
		static ParticleAssetLibrary instance;
		return instance;
	}

	// shared desc for this asset. Missing file -> default desc (still shared, can be saved later)
	std::shared_ptr<ParticleSystemDesc> Get(const std::string& name);

	// re-reads the file into the existing desc, so live emitters pick it up
	bool Reload(const std::string& name, std::string* message = nullptr);

	bool Save(const std::string& name, std::string* message = nullptr);

	// writes desc as a new asset and makes it the shared desc for that name
	bool SaveAs(const std::string& name, const ParticleSystemDesc& desc, std::string* message = nullptr);

	bool Exists(const std::string& name) const;

	// file names in assets/particles without ".json", sorted
	std::vector<std::string> GetAssetNames() const;

	static std::string GetPath(const std::string& name);

	static bool ToJsonText(const ParticleSystemDesc& desc, std::string& outText);
	static bool FromJsonText(const std::string& text, ParticleSystemDesc& outDesc, std::string* message = nullptr);

private:
	ParticleAssetLibrary() = default;

	std::unordered_map<std::string, std::shared_ptr<ParticleSystemDesc>> assets;
};
