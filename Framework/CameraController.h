#pragma once
#include "MonoBehavior.h"

#include <algorithm>

class Camera2D;
class StageAreaComponent;

class CameraController : public MonoBehavior
{
public:
	// 画面に映す範囲の初期値。
	// 小さいほどプレイヤーに近づき、画面に映るステージが狭くなる。
	static constexpr float defaultGameplayViewRange = 0.65f;

	float GetGameplayViewRange() const
	{
		return gameplayViewRange;
	}

	void SetGameplayViewRange(float value);

	void Awake() override;
	void LateUpdate(float deltaTime) override;

	////シーン遷移注かどうかの確認
	bool IsTransitioning() const
	{
		return isTransitioning;
	}

	//リトライなどのときプレイヤーへカメラを即座に合わせる
	void SnapToTarget();

	//カメラがプレイヤーを追いかける速さ
	float GetFollowSharpness() const
	{
		return followSharpness;
	}

	void SetFollowSharpness(float value)
	{
		followSharpness = std::clamp(value, 0.1f, 30.0f);
	}

	//エリア移動時にカメラが移動する時間
	float GetTransitionDuration() const
	{
		return transitionDuration;
	}

	void SetTransitionDuration(float value)
	{
		transitionDuration = std::clamp(value, 0.0f, 2.0f);
	}

private:
	int FindRoom(const DirectX::XMFLOAT3& position)  const;

	DirectX::XMFLOAT2 ClampToRoom(DirectX::XMFLOAT2 position, int roomIndex) const;

	Camera2D* camera = nullptr;
	int currentRoom = -1;

	DirectX::XMFLOAT2 transitionStart = {};
	DirectX::XMFLOAT2 transitionTarget = {};

	float viewWidth = 1366.0f;
	float viewHeight = 768.0f;

	float transitionTimer = 0.0f;
	float transitionDuration = 0.50f;

	bool isTransitioning = false;

	// カメラが追従する速さ。大きくすると速く、小さくするとゆっくり動く。
	float followSharpness = 10.0f;

	const StageAreaComponent* GetRoomArea(int roomIndex) const;
	int GetRoomCount() const;

	float gameplayViewRange = defaultGameplayViewRange;
};
