#pragma once

#include <cmath>

#include "GameObject.h"
#include "IComponent.h"

//ステージごとの範囲とその中でカメラが動ける範囲を管理する
// 負の値を設定すると、カメラ範囲がエリア内側に狭まる。
class StageAreaComponent :public IComponent
{
public:
	//ステージ範囲やカメラ範囲を表す
	struct Bounds
	{
		float minX = 0.0f;
		float maxX = 0.0f;
		float minY = 0.0f;
		float maxY = 0.0f;
	};

	//ステージの端からカメラ範囲を広げる量を設定
	void SetCameraExtensions(float left, float right, float bottom, float top)
	{
		cameraLeftExtension = left;
		cameraRightExtension = right;
		cameraBottomExtension = bottom;
		cameraTopExtension = top;
	}

	float GetCameraLeftExtension() const
	{
		return cameraLeftExtension;
	}

	float GetCameraRightExtension() const
	{
		return cameraRightExtension;
	}

	float GetCameraBottomExtension() const
	{
		return cameraBottomExtension;
	}

	float GetCameraTopExtension() const
	{
		return cameraTopExtension;
	}

	//オブジェクトの位置とスケールから、ステージの矩形を取得
	Bounds GetStageBounds() const
	{
		if (owner == nullptr)
		{
			return{};
		}

		const TransformComponent* transform = owner->GetTransform();

		if (transform == nullptr)
		{
			return{};
		}

		const DirectX::XMFLOAT3 position = transform->GetPosition();
		const DirectX::XMFLOAT3 scale = transform->GetScale();

		//スケールの半分を中心位置から引き、矩形の端を求める
		const float halfWidth = std::abs(scale.x) * 0.5f;
		const float halfHeight = std::abs(scale.y) * 0.5f;

		return
		{
			position.x - halfWidth,
			position.x + halfWidth,
			position.y - halfHeight,
			position.y + halfHeight
		};
	}

	//ステージ範囲に設定したスケールを反映した、カメラの移動範囲を取得する
	Bounds GetCameraBounds() const
	{
		Bounds bounds = GetStageBounds();

		bounds.minX -= cameraLeftExtension;
		bounds.maxX += cameraRightExtension;
		bounds.minY -= cameraBottomExtension;
		bounds.maxY += cameraTopExtension;

		//内側へ狭めすぎて端が逆転した場合はその軸の中央に
		NormalizeAxis(bounds.minX, bounds.maxX);
		NormalizeAxis(bounds.minY, bounds.maxY);

		return bounds;
	}

	// プレイヤーの位置がステージエリア内かどうか調べる。
	bool ContainsPosition(const DirectX::XMFLOAT3& position) const
	{
		const Bounds bounds = GetStageBounds();

		return
			position.x >= bounds.minX &&
			position.x < bounds.maxX &&
			position.y >= bounds.minY &&
			position.y < bounds.maxY;
	}

private:
	//最小値が最大値を超えた場合、その軸の範囲を一店にする
	void NormalizeAxis(float& minimum, float& maximum) const
	{
		if (minimum > maximum)
		{
			const float center = (minimum + maximum) * 0.5f;
			minimum = center;
			maximum = center;
		}
	}

	// 0ならカメラ範囲はステージ範囲と同じ。
	float cameraLeftExtension = 0.0f;
	float cameraRightExtension = 0.0f;
	float cameraBottomExtension = 0.0f;
	float cameraTopExtension = 0.0f;
};