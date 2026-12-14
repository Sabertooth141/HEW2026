#pragma once
#include <memory>
#include <string>
#include <vector>
#include <DirectXMath.h>

#include "GameObject.h"
#include "GameContext.h"

class TextRenderer;

class Scene
{
public:
	explicit Scene(GameContext& inCtx) : context(inCtx)
	{
	}

	virtual ~Scene() = default;
	Scene& operator=(const Scene&) = delete;

	GameObject* Instantiate(const std::string& prefab, const DirectX::XMFLOAT3& pos);
	GameObject* InstantiateAsLayout(const std::string& prefab, const DirectX::XMFLOAT3& pos);
	GameObject* Add2DObject();
	void Destroy(GameObject* object);

	virtual void OnEnter()
	{
	}

	virtual void OnUpdate(float deltaTime)
	{
	}

	virtual void OnExit()
	{
	}

	virtual void OnDrawUI(TextRenderer& text)
	{
	}

	void Update(float deltaTime);

	void Clear();

	void FlushPending();

	bool IsPendingDestroy(const GameObject* obj) const;

	// 生成待ち（pendingSpawn）も含めて探す。削除待ちのオブジェクトは nullptr
	GameObject* FindByInstanceId(std::uint64_t id) const;

	const std::vector<std::unique_ptr<GameObject>>& GetObjects() const
	{
		return objects;
	}

	std::vector<std::unique_ptr<GameObject>>& GetObjects()
	{
		return objects;
	}

	PhysicsSystem& GetPhysics() const
	{
		return context.physicsSys;
	}

	RenderSystem& GetRender() const
	{
		return context.renderSys;
	}

	ParticleSystemManager& GetParticles() const
	{
		return context.particleSys;
	}

protected:
	GameContext& context;

private:
	void UnregisterFromSys(GameObject* obj);

	std::vector<std::unique_ptr<GameObject>> objects;
	std::vector<std::unique_ptr<GameObject>> pendingSpawn;
	std::vector<GameObject*> pendingDestroy;
	bool isClearing = false;
};