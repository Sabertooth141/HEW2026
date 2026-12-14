#pragma once
#include "Renderer.h"
#include "ParticleSystemManager.h"
#include "SpriteRenderSystem.h"

class RenderSystem
{
public:
	RenderSystem(Renderer& renderer) : renderer(renderer)
	{
	}

	void Register(AnimatorComponent* sprite)
	{
		spriteSystem.Register(sprite);
	}

	void Unregister(GameObject* object)
	{
		spriteSystem.Unregister(object);
	}

	void Render()
	{
		Render2DPass();
	}

	// particles are drawn between sprites by RenderLayer / sortOrder
	void SetParticleSystem(ParticleSystemManager* inParticles)
	{
		particles = inParticles;
	}

	void SetCullingEnabled(const bool inEnabled)
	{
		spriteSystem.SetCullingEnabled(inEnabled);
	}

	bool IsCullingEnabled() const
	{
		return spriteSystem.IsCullingEnabled();
	}

	int GetDrawnSpriteCount() const
	{
		return spriteSystem.GetDrawnCount();
	}

	int GetCulledSpriteCount() const
	{
		return spriteSystem.GetCulledCount();
	}

private:
	void Render2DPass()
	{
		renderer.Set2DMode();

		const ViewRect2D view = renderer.GetViewRect2D();
		if (particles)
		{
			particles->PrepareRender(view);
		}

		spriteSystem.Render(view, particles);

		// particles above every sprite (UI layer, or nothing else to sort against)
		if (particles)
		{
			particles->DrawRemaining();
		}
	}

private:
	SpriteRenderSystem spriteSystem;
	Renderer& renderer;
	ParticleSystemManager* particles = nullptr;
};