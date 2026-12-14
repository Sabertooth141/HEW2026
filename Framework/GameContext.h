#pragma once

class Camera2D;
class Renderer;
class PhysicsSystem;
class ScriptSystem;
class AnimationSystem;
class RenderSystem;
class Scene;
class Keyboard;
class Mouse;
class SceneManager;
class SoundManager;
class Window;
class ParticleSystemManager;

struct GlobalContext
{
    float playTime = 0.f;
};

struct GameContext
{
    Renderer& renderer;
    PhysicsSystem& physicsSys;
    ScriptSystem& scriptSys;
    AnimationSystem& animationSys;
    RenderSystem& renderSys;
    Camera2D& camera;
    Keyboard& keyboard;
    Mouse& mouse;
    SoundManager& soundManager;
    Window& window;
    ParticleSystemManager& particleSys;

    Scene* gameScene = nullptr;
    SceneManager* sceneManager = nullptr;
    GlobalContext globalContext;
};