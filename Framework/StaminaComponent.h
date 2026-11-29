
#pragma once

#include <algorithm>
#include "MonoBehavior.h"

class StaminaComponent : public MonoBehavior
{
public:
    // 毎フレームのスタミナ更新
    void Update(float deltaTime) override;

    // ダッシュを開始できるか確認
    bool CanStartDash() const;

    // ダッシュ開始
    bool StartDash();

    // ダッシュ終了
    void StopDash();

    // スタミナを消費
    void Consume(float amount);

    // 現在のスタミナを取得
    float GetCurrentStamina() const
    {
        return currentStamina;
    }

    // 最大スタミナを取得
    float GetMaxStamina() const
    {
        return maxStamina;
    }

    // ダッシュ中か確認
    bool IsDashing() const
    {
        return isDashing;
    }

    // ダッシュがスタミナ切れで終了したか
    bool IsDashDepleted() const
    {
        return dashDepleted;
    }

    // スタミナを最大まで回復
    void RecoverAll();

    // 設定値
    float maxStamina = 100.f;

    // ダッシュ中の毎秒消費量
    float dashDrainPerSecond = 25.f;

    // 毎秒の回復量
    float recoveryPerSecond = 20.f;

    // ダッシュ開始に必要な最低スタミナ
    float minimumDashStamina = 20.f;

    // 壁キックの消費量
    float wallKickCost = 15.f;

    // スライディングの消費量
    float slideCost = 20.f;

    // ダッシュ中ジャンプの消費量
    float dashJumpCost = 10.f;

private:
    float currentStamina = 100.f;

    bool isDashing = false;

    bool dashDepleted = false;
};

