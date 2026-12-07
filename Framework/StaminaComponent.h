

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

    // 最大スタミナを設定
    void SetMaxStamina(float amount)
    {
        maxStamina = std::max(0.0f, amount);
        currentStamina = std::min(currentStamina, maxStamina);
    }

    // アクションに必要な最低スタミナ量を設定
    void SetMinimumActivationAmount(float amount)
    {
        minimumActivationAmount = std::max(0.0f, amount);
    }

    // 通常時の毎秒回復量を設定
    void SetRecoveryPerSecond(float amount)
    {
        recoveryPerSecond = std::max(0.0f, amount);
    }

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

    // スタミナ残量の割合を取得
    float GetRatio() const
    {
        if (maxStamina <= 0.0f) return 0.0f;
        return std::clamp(currentStamina / maxStamina, 0.0f, 1.0f);
    }

    // スタミナ切れか確認
    bool IsEmpty() const
    {
        return currentStamina <= 0.0f;
    }

    // 最低発動量以上あるか確認
    bool CanStartAction() const
    {
        return currentStamina >= minimumActivationAmount;
    }

    // 一回分のスタミナ消費
    bool TryConsume(float amount)
    {
        if (amount < 0.0f || !CanStartAction() || currentStamina < amount)
            return false;

        currentStamina = std::max(0.0f, currentStamina - amount);
        return true;
    }

    // 継続的なスタミナ消費
    bool Drain(float amount)
    {
        if (amount > 0.0f)
            currentStamina = std::max(0.0f, currentStamina - amount);

        return !IsEmpty();
    }

    // 指定量を回復
    void Recover(float amount)
    {
        if (amount <= 0.0f) return;
        currentStamina = std::min(maxStamina, currentStamina + amount);
    }

    // スタミナを最大まで回復
    void RecoverAll();

    // 自然回復の有効・無効
    void SetRecoveryEnabled(bool enabled)
    {
        isRecoveryEnabled = enabled;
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

    // 設定値
    float maxStamina = 100.f;
    float dashDrainPerSecond = 25.f;
    float recoveryPerSecond = 20.f;
    float minimumDashStamina = 20.f;
    float wallKickCost = 15.f;
    float slideCost = 20.f;
    // ダッシュ中ジャンプの追加スタミナ消費量（毎秒）
    float dashJumpDrainPerSecond = 20.f;
    float minimumActivationAmount = 10.f;

private:
    float currentStamina = 100.f;
    

    bool isDashing = false;
    bool dashDepleted = false;
    bool isRecoveryEnabled = true;
};

