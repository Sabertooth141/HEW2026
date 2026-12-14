#include "Scene.h"
#include "PrefabRegistry.h"
#include "SpriteVertex.h"
#include "App.h"

GameObject* Scene::Instantiate(const std::string& prefab, const DirectX::XMFLOAT3& pos)
{
	if (isClearing)
	{
		return nullptr;
	}

	const PrefabFn* prefabFunction = PrefabRegistry::Instance().Find(prefab);
	if (!prefabFunction)
	{
		assert(false && "Scene::Instantiate: unknown prefab");
		return nullptr;
	}

	MeshData quad = MakeSpriteQuad();
	auto object = std::make_unique<GameObject>(
		quad.vertices, quad.indices, context);

	object->SetName(prefab);
	object->SetPrefabName(prefab);
	object->GetTransform()->SetPosition(pos);
	(*prefabFunction)(*object);

	GameObject* raw = object.get();
	pendingSpawn.push_back(std::move(object));
	return raw;
}

GameObject* Scene::InstantiateAsLayout(const std::string& prefab, const DirectX::XMFLOAT3& pos)
{
	GameObject* object = Instantiate(prefab, pos);
	if (object)
	{
		object->SetLayoutObject(true);
	}

	return object;
}

GameObject* Scene::Add2DObject()
{
	if (isClearing)
	{
		return nullptr;
	}

	MeshData quad = MakeSpriteQuad();
	auto object = std::make_unique<GameObject>(quad.vertices, quad.indices, context);
	objects.push_back(std::move(object));

	return objects.back().get();
}

void Scene::Destroy(GameObject* object)
{
	if (!object)
	{
		return;
	}

	if (std::ranges::find(pendingDestroy, object) != pendingDestroy.end())
	{
		return;
	}

	pendingDestroy.push_back(object);
}

void Scene::Update(float deltaTime)
{
	for (auto& object : objects)
		object->Update(deltaTime);
}

void Scene::Clear()
{
	isClearing = true;
	for (auto& obj : objects)
	{
		UnregisterFromSys(obj.get());
	}

	for (auto& obj : pendingSpawn)
	{
		UnregisterFromSys(obj.get());
	}
	objects.clear();
	pendingSpawn.clear();
	pendingDestroy.clear();
	isClearing = false;
}

void Scene::FlushPending()
{
	for (GameObject* object : pendingDestroy)
	{
		UnregisterFromSys(object);
	}

	std::erase_if(objects, [this](const std::unique_ptr<GameObject>& p)
		{
			return std::ranges::find(pendingDestroy, p.get()) != pendingDestroy.end();
		});

	// A pickup can be collected on the same frame it was instantiated.
	std::erase_if(pendingSpawn, [this](const std::unique_ptr<GameObject>& p)
		{
			return std::ranges::find(pendingDestroy, p.get()) != pendingDestroy.end();
		});
	pendingDestroy.clear();

	for (auto& object : pendingSpawn)
	{
		objects.push_back(std::move(object));
	}
	pendingSpawn.clear();
}

bool Scene::IsPendingDestroy(const GameObject* obj) const
{
	return std::ranges::find(pendingDestroy, obj) != pendingDestroy.end();
}

GameObject* Scene::FindByInstanceId(const std::uint64_t id) const
{
	const auto matches = [id](const std::unique_ptr<GameObject>& obj)
		{
			return obj->GetInstanceId() == id;
		};

	GameObject* found = nullptr;
	if (const auto it = std::ranges::find_if(objects, matches); it != objects.end())
	{
		found = it->get();
	}
	else if (const auto spawnIt = std::ranges::find_if(pendingSpawn, matches); spawnIt != pendingSpawn.end())
	{
		found = spawnIt->get();
	}

	if (!found || IsPendingDestroy(found))
	{
		return nullptr;
	}

	return found;
}

void Scene::UnregisterFromSys(GameObject* object)
{
	context.physicsSys.Unregister(object);
	context.scriptSys.Unregister(object);

	if (auto* anim = object->GetComponent<AnimatorComponent>())
	{
		context.animationSys.Unregister(anim);
	}

	context.renderSys.Unregister(object);
	context.particleSys.Unregister(object);
}