#include "CameraController.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "Camera2D.h"
#include "GameObject.h"
#include "WindowSettings.h"
#include "Scene.h"
#include "StageAreaComponent.h"

namespace
{

	float ClampAxis(
		float value,
		float minimum,
		float maximum,
		float viewSize)
	{
		// 部屋が画面より小さい場合は、その軸の中央に固定する。
		if (maximum - minimum <= viewSize)
		{
			return (minimum + maximum) * 0.5f;
		}

		// 画面が部屋の外へはみ出さない範囲にカメラ位置を収める。
		return std::clamp(
			value,
			minimum + viewSize * 0.5f,
			maximum - viewSize * 0.5f);
	}
}

void CameraController::Awake()
{
	MonoBehavior::Awake();
	camera = &owner->GetContext().camera;

	//viewWidth = static_cast<float>(WIN_WIDTH);
	//viewHeight = static_cast<float>(WIN_HEIGHT);

	// ズーム後に画面へ映るワールドサイズを計算する。
	//viewWidth =
	//	static_cast<float>(WIN_WIDTH) * gameplayViewRange;

	//viewHeight =
	//	static_cast<float>(WIN_HEIGHT) * gameplayViewRange;

	SetGameplayViewRange(gameplayViewRange);

	//開始時はカメラをプレイヤーに合わせる
	SnapToTarget();
}

const StageAreaComponent* CameraController::GetRoomArea(
	int roomIndex) const
{
	if (owner == nullptr)
	{
		return nullptr;
	}

	Scene* scene = owner->GetContext().gameScene;

	if (scene == nullptr)
	{
		return nullptr;
	}

	int currentIndex = 0;

	for (const auto& object : scene->GetObjects())
	{
		const StageAreaComponent* stageArea =
			object->GetComponent<StageAreaComponent>();

		if (stageArea == nullptr)
		{
			continue;
		}

		if (currentIndex == roomIndex)
		{
			return stageArea;
		}

		++currentIndex;
	}

	return nullptr;
}

int CameraController::GetRoomCount() const
{
	if (owner == nullptr)
	{
		return 0;
	}

	Scene* scene = owner->GetContext().gameScene;

	if (scene == nullptr)
	{
		return 0;
	}

	int count = 0;

	for (const auto& object : scene->GetObjects())
	{
		if (object->GetComponent<StageAreaComponent>() != nullptr)
		{
			++count;
		}
	}

	return count;
}

int CameraController::FindRoom(
	const DirectX::XMFLOAT3& position) const
{
	// エリアが重なっている場合、現在のエリアを優先して
	// 境界付近でカメラが行き来するのを防ぐ。
	if (const StageAreaComponent* currentArea =
		GetRoomArea(currentRoom))
	{
		if (currentArea->ContainsPosition(position))
		{
			return currentRoom;
		}
	}

	const int roomCount = GetRoomCount();

	for (int i = 0; i < roomCount; ++i)
	{
		const StageAreaComponent* stageArea = GetRoomArea(i);

		if (stageArea != nullptr &&
			stageArea->ContainsPosition(position))
		{
			return i;
		}
	}

	return -1;
}

DirectX::XMFLOAT2 CameraController::ClampToRoom(
	DirectX::XMFLOAT2 position,
	int roomIndex) const
{
	const StageAreaComponent* stageArea =
		GetRoomArea(roomIndex);

	if (stageArea == nullptr)
	{
		return position;
	}

	const StageAreaComponent::Bounds bounds =
		stageArea->GetCameraBounds();

	return
	{
		ClampAxis(position.x, bounds.minX, bounds.maxX, viewWidth),
		ClampAxis(position.y, bounds.minY, bounds.maxY, viewHeight)
	};
}

void CameraController::LateUpdate(float deltaTime)
{
	if (camera == nullptr)
	{
		return;
	}

	if (currentRoom < 0)
	{
		SnapToTarget();
		return;
	}

	const auto playerPosition = owner->GetTransform()->GetPosition();
	const float dt = (std::max)(0.0f, deltaTime);

	if (!isTransitioning)
	{
		const int nextRoom = FindRoom(playerPosition);

		// 未配置の領域に出た場合は現在の部屋を維持する。
		if (nextRoom >= 0 && nextRoom != currentRoom)
		{
			transitionStart = camera->GetPosition();
			currentRoom = nextRoom;

			transitionTarget = ClampToRoom(
				{ playerPosition.x, playerPosition.y },
				currentRoom);

			transitionTimer = 0.0f;
			isTransitioning = true;
		}
	}

	if (isTransitioning)
	{
		// 切り替え中は通常の追従処理を実行しない。
		if (transitionDuration <= 0.0f)
		{
			camera->SetPosition(transitionTarget);
			isTransitioning = false;
			return;
		}

		transitionTimer = (std::min)(
			transitionTimer + dt, transitionDuration);

		float progress = transitionTimer / transitionDuration;

		// スクロール開始・終了を滑らかにする。
		progress = progress * progress * (3.0f - 2.0f * progress);

		camera->SetPosition(
			{
				transitionStart.x +
					(transitionTarget.x - transitionStart.x) * progress,
				transitionStart.y +
					(transitionTarget.y - transitionStart.y) * progress
			});

		if (transitionTimer >= transitionDuration)
		{
			camera->SetPosition(transitionTarget);
			isTransitioning = false;
		}

		return;
	}

	// 通常時は、現在の部屋の中だけでプレイヤーを追う。
	const auto target = ClampToRoom(
		{ playerPosition.x, playerPosition.y },
		currentRoom);

	const auto current = camera->GetPosition();
	const float amount = 1.0f - std::exp(-followSharpness * dt);

	camera->SetPosition(ClampToRoom(
		{
			current.x + (target.x - current.x) * amount,
			current.y + (target.y - current.y) * amount
		}, currentRoom));
}

void CameraController::SnapToTarget()
{
	if (camera == nullptr || owner == nullptr)
	{
		return;
	}

	const DirectX::XMFLOAT3 position =
		owner->GetTransform()->GetPosition();

	currentRoom = FindRoom(position);

	// どのエリアにも入っていない場合は、一番近いエリアを探す。
	if (currentRoom < 0)
	{
		const int roomCount = GetRoomCount();
		float nearestDistance =
			(std::numeric_limits<float>::max)();

		for (int i = 0; i < roomCount; ++i)
		{
			const StageAreaComponent* stageArea =
				GetRoomArea(i);

			if (stageArea == nullptr)
			{
				continue;
			}

			// 最近接エリアの探索には、カメラ範囲ではなく
			// ステージエリア自体の範囲を使う。
			const StageAreaComponent::Bounds bounds =
				stageArea->GetStageBounds();

			const float closestX =
				std::clamp(position.x, bounds.minX, bounds.maxX);

			const float closestY =
				std::clamp(position.y, bounds.minY, bounds.maxY);

			const float dx = position.x - closestX;
			const float dy = position.y - closestY;
			const float distance = dx * dx + dy * dy;

			if (distance < nearestDistance)
			{
				nearestDistance = distance;
				currentRoom = i;
			}
		}
	}

	// エリアがまだ1つもない場合はプレイヤー位置に合わせる。
	if (currentRoom < 0)
	{
		const DirectX::XMFLOAT2 target =
		{
			position.x,
			position.y
		};

		camera->SetPosition(target);
		transitionStart = target;
		transitionTarget = target;
		transitionTimer = 0.0f;
		isTransitioning = false;
		return;
	}

	const DirectX::XMFLOAT2 target =
		ClampToRoom({ position.x, position.y }, currentRoom);

	camera->SetPosition(target);

	transitionStart = target;
	transitionTarget = target;
	transitionTimer = 0.0f;
	isTransitioning = false;
}

void CameraController::SetGameplayViewRange(float value)
{
	// 0.35より小さい値や、極端に広い値にならないよう制限する。
	gameplayViewRange = std::clamp(value, 0.35f, 1.1f);

	// カメラがエリア内で動ける範囲も、表示倍率に合わせて更新する。
	viewWidth = static_cast<float>(WIN_WIDTH) * gameplayViewRange;
	viewHeight = static_cast<float>(WIN_HEIGHT) * gameplayViewRange;
}