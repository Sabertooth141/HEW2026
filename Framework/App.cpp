#include "App.h"
#include "AnimatorComponent.h"
#include "CameraController.h"
#include "CollisionTests.h"
#include "GameObject.h"
#include "GameScene.h"
#include "Material.h"
#include "ModelReader.h"
#include "MonoBehavior.h"
#include "PrefabRegistry.h"
#include "ResultScene.h"
#include "SpriteRendererComponent.h"
#include "SpriteVertex.h"
#include "TextLabel.h"
#include "TitleScene.h"
#include "WindowSettings.h"

#include <Windows.h>
#include <memory>

App::App(const std::string& cmdLine) : cmdLine(cmdLine),
wnd(WIN_WIDTH, WIN_HEIGHT, L"DXPractice"),
renderer(wnd.GetRenderer()), debugRenderer(renderer),
textRenderer(renderer, L"Consolas", 18),
renderSystem(RenderSystem(renderer)),
particleSystem(renderer),
gameContext{
	renderer, physicsSystem, scriptSystem, animationSystem, renderSystem, camera,
	wnd.keyboard, wnd.mouse,soundManager,wnd, particleSystem
},
sceneManager(gameContext)
{
	gameContext.sceneManager = &sceneManager;
	renderSystem.SetParticleSystem(&particleSystem);
}

App::~App()
{
	soundManager.Shutdown();
}

int App::Run()
{
	Init();

	timer.Mark();
	while (true)
	{
		if (const auto exitCode = Window::ProcessMessages())
		{
			return 0;
		}

		//const float deltaTime = timer.Mark();
		// 毎フレームの実経過時間を測る。
		const float measuredDeltaTime = timer.Mark();

		// 1フレームで進めるゲーム時間に上限を設ける。
		const float deltaTime =
			std::min(measuredDeltaTime, 1.0f / 30.0f);

		HandleInput(deltaTime);
		Update(deltaTime);
		Draw(deltaTime);

		wnd.keyboard.EndFrame();
	}
}

void App::Init()
{
	//XAudio2と音声出力先を初期化
	const HRESULT soundResult = soundManager.Initialize();
	if (FAILED(soundResult))
	{
		OutputDebugStringA("SoundManagerの初期化に失敗しました");
	}

	RegisterPrefabs();
	RegisterCollisionTests();


	sceneManager.Register<TitleScene>("Title");
	sceneManager.Register<GameScene>("Game");
	sceneManager.Register<ResultScene>("Result");
	sceneManager.RequestChange(sceneManager.IsRegistered(cmdLine) ? cmdLine : "Title");

	wnd.mouse.EnableRaw();
	imGui.Init(wnd.GetHwnd(), renderer.GetDevice().Get(), renderer.GetContext().Get());
}

void App::Update(float deltaTime)
{
	soundManager.Update();

	Scene* scene = sceneManager.GetCurrScene();
	if (scene && !sceneManager.IsTransitioning())
	{
		const bool isTicking = editor.ShouldTick();
		if (isTicking)
		{
			scene->Update(deltaTime);
			scene->OnUpdate(deltaTime);
			scriptSystem.Update(deltaTime);
			physicsSystem.Update(deltaTime);
			scriptSystem.LateUpdate(deltaTime);
			animationSystem.Update(deltaTime);
		}

		// after physics + LateUpdate so emitters and colliders are in their final place.
		// While the game is stopped only emitters previewed in the editor run.
		particleSystem.Update(deltaTime, physicsSystem, isTicking);
		scene->FlushPending();
	}
	sceneManager.Update(deltaTime); // switch happens here
	
}

void App::HandleInput(float deltaTime)
{
#ifndef NDEBUG
	if (wnd.keyboard.KeyIsTriggered(VK_F1))
	{
		editor.ToggleVisible();
	}
#endif

}

void App::Draw(float deltaTime)
{
	renderer.BeginFrame(0, 0, 0);
	imGui.BeginFrame();
	textRenderer.Begin();

	debugRenderer.Begin();

	// ズームはゲームプレイ中だけにする。
	// 編集モードや一時停止中は、エディターの座標操作がずれないよう通常倍率に戻す。
	const bool useGameplayZoom =
		sceneManager.GetCurrSceneName() == "Game" &&
		!editor.IsEditMode() &&
		!editor.IsPaused();

	float gameplayViewRange =CameraController::defaultGameplayViewRange;

	if (Scene* currentScene = sceneManager.GetCurrScene())
	{
		for (const auto& object : currentScene->GetObjects())
		{
			const CameraController* cameraController =object->GetComponent<CameraController>();

			if (cameraController != nullptr)
			{
				gameplayViewRange =cameraController->GetGameplayViewRange();
				break;
			}
		}
	}
	const float viewRange = useGameplayZoom ? gameplayViewRange : 1.f;
	renderer.Set2DViewRange(viewRange);
	editor.SetViewRange(viewRange);

	renderer.SetView(camera.GetView());
	renderer.Set2DMode();
	renderSystem.Render();

	if (Scene* scene = sceneManager.GetCurrScene())
	{
		DrawTextLabels(*scene);
		DebugRender(*scene);
		DebugTextRender(*scene, deltaTime);
		scene->OnDrawUI(textRenderer);
	}

	editor.Draw(sceneManager, camera);

	debugRenderer.Flush(renderer);
	textRenderer.Flush(renderer);

	imGui.EndFrame();
	renderer.EndFrame();
}

void App::DebugRender(Scene& scene)
{
	// 当たり判定の枠を表示
	for (auto& go : scene.GetObjects())
	{
		if (auto* col = go->GetComponent<BoxCollider2D>())
		{
			debugRenderer.DrawBox(
				col->GetWorldOBB().GetCorners(),
				{0, 1, 0, 1});
		}
	}
}

void App::DebugTextRender(Scene& scene, float deltaTime)
{
	textRenderer.DebugLine("%.1f fps  (%.2f ms)", deltaTime > 0.f ? 1.f / deltaTime : 0.f, deltaTime * 1000.f);
	textRenderer.DebugLine("scene %s", sceneManager.GetCurrSceneName().c_str());
	textRenderer.DebugLine("objects %zu", scene.GetObjects().size());
	textRenderer.DebugLine(TextColor::Cyan, "cam y %.0f", camera.GetPosition().y);
	if (editor.IsEditMode())
	{
		textRenderer.DebugLine(TextColor::Yellow, "EDIT MODE - game stopped (F1 > Play)");
	}
}

void App::DrawTextLabels(Scene& scene)
{
	const DirectX::XMFLOAT2 camPos = camera.GetPosition();

	for (const auto& obj : scene.GetObjects())
	{
		const auto& textLabel = obj->GetComponent<TextLabel>();

		if (!textLabel || textLabel->text.empty())
		{
			continue;
		}

		if (textLabel->isDrawingScreen)
		{
			textRenderer.DrawScreen(textLabel->text, textLabel->posOffset);
		}
		else
		{
			const DirectX::XMFLOAT3 pos = obj->GetTransform()->GetPosition();
			textRenderer.DrawWorld(textLabel->text, {
				                       pos.x + textLabel->posOffset.x,
				                       pos.y + textLabel->posOffset.y
			                       });
		}
	}
}
