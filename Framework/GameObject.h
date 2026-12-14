#pragma once
#include <cstdint>
#include <typeindex>
#include <unordered_map>

#include "AnimationSystem.h"
#include "BoxCollider2D.h"
#include "MaterialComponent.h"
#include "MeshComponent.h"
#include "MonoBehavior.h"
#include "PhysicsSystem.h"
#include "ScriptSystem.h"
#include "RenderSystem.h"
#include "GameContext.h"
#include "ObjectTags.h"
#include "ParticleSystemComponent.h"
#include "ParticleSystemManager.h"

class Rigidbody2DComponent;
class PhysicsSystem;
struct GameContext;
struct CollisionManifold;
class ModelReader;
class Renderer;

class GameObject
{
public:
	// for 3d
	GameObject(const MaterialData& matData, const ModelReader& modelReader, GameContext& context,
		const std::wstring& vsPath = L"VertexShader.cso", const std::wstring& psPath = L"PixelShader.cso");
	// for 2d
	GameObject(const std::vector<Vertex>& vertices, const std::vector<unsigned int>& indices, GameContext& context,
		const std::wstring& vsPath = L"SpriteVertexShader.cso",
		const std::wstring& psPath = L"SpritePixelShader.cso");
	GameObject(Renderer& renderer);

	void Update(float deltaTime);

	template <typename T, typename... Args>
	T& AddComponent(Args&&... args)
	{
		std::unique_ptr<T> comp = std::make_unique<T>(std::forward<Args>(args)...);
		T& ref = *comp;
		ref.owner = this;

		if constexpr (std::is_base_of_v<MonoBehavior, T>)
		{
			scriptSystem->RegisterScript(&ref);
		}
		else if constexpr (std::is_base_of_v<AnimatorComponent, T>)
		{
			animationSystem->Register(&ref);
			renderSystem->Register(&ref);
		}
		else if constexpr (std::is_base_of_v<Rigidbody2DComponent, T>)
		{
			physicsSystem->AttachRBToEntry(this, &ref);
		}
		else if constexpr (std::is_base_of_v<Collider2D, T>)
		{
			physicsSystem->AttachColliderToEntry(this, &ref);
		}
		else if constexpr (std::is_base_of_v<ParticleSystemComponent, T>)
		{
			context->particleSys.Register(&ref);
		}

		components[typeid(T)] = std::move(comp);
		return ref;
	}

	template <typename T>
	T* GetComponent()
	{
		auto res = components.find(typeid(T));
		if (res != components.end())
		{
			return static_cast<T*>(res->second.get());
		}
		return nullptr;
	}

	template <typename T>
	const T* GetComponent() const
	{
		auto it = components.find(typeid(T));

		if (it == components.end())
		{
			return nullptr;
		}

		return static_cast<const T*>(it->second.get());
	}

	void NotifyColliderEnter2D(const GameObject& other) const;
	void NotifyColliderStay2D(const GameObject& other) const;
	void NotifyColliderLeave2D(const GameObject& other) const;

	void NotifyColliderEnter2D(const GameObject& other, const CollisionManifold& manifold) const;

	void NotifyColliderStay2D(const GameObject& other, const CollisionManifold& manifold) const;

	Renderer& GetRenderer() const
	{
		return *renderer;
	}

	GameContext& GetContext() const
	{
		return *context;
	}

	TransformComponent* GetTransform();
	std::vector<std::unique_ptr<MeshComponent>>& GetMeshes();

	const TransformComponent* GetTransform() const
	{
		return GetComponent<TransformComponent>();
	}

	ObjectTag GetTag() const
	{
		return tag;
	}

	void SetTag(ObjectTag inTag)
	{
		tag = inTag;
	}

	const std::string& GetName() const
	{
		return objName;
	}

	void SetName(const std::string& inName)
	{
		objName = inName;
	}

	std::string GetPrefabName() const
	{
		return prefabName;
	}

	void SetPrefabName(const std::string& inName)
	{
		prefabName = inName;
	}

	// 生成ごとに一意な ID（再利用されない）。エディタの Undo/Redo でオブジェクトを指すのに使う
	std::uint64_t GetInstanceId() const
	{
		return instanceId;
	}

	bool IsLayoutObject() const
	{
		return isLayoutObject;
	}

	void SetLayoutObject(const bool inIsLayout)
	{
		isLayoutObject = inIsLayout;
	}

private:
	ObjectTag tag = ObjectTag::DEFAULT;
	std::unordered_map<std::type_index, std::unique_ptr<IComponent>> components;
	std::vector<std::unique_ptr<MeshComponent>> meshes;

	GameContext* context;
	Renderer* renderer = nullptr;
	ScriptSystem* scriptSystem = nullptr;
	AnimationSystem* animationSystem = nullptr;
	RenderSystem* renderSystem = nullptr;
	PhysicsSystem* physicsSystem = nullptr;

	std::string objName = "GameObject";
	std::string prefabName;
	bool isLayoutObject = false;

	inline static std::uint64_t nextInstanceId = 1;
	std::uint64_t instanceId = nextInstanceId++;
};