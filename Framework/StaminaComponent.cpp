
#include "StaminaComponent.h"

// 毎フレームのスタミナ更新
void StaminaComponent::Update(float deltaTime)
{
    if (isDashing)
    {
        // ダッシュ中は時間に応じて消費
        currentStamina -= dashDrainPerSecond * deltaTime;

        if (currentStamina <= 0.f)
        {
            currentStamina = 0.f;

            // スタミナ切れでダッシュ終了
            isDashing = false;
            dashDepleted = true;
        }
    }
    else if (isRecoveryEnabled)
    {
        // ダッシュしていない間は回復
        currentStamina += recoveryPerSecond * deltaTime;

        currentStamina =
            std::min(currentStamina, maxStamina);
    }
}

// ダッシュを開始できるか確認
bool StaminaComponent::CanStartDash() const
{
    return currentStamina >= minimumDashStamina;
}

// ダッシュ開始
bool StaminaComponent::StartDash()
{
    if (!CanStartDash())
    {
        return false;
    }

    isDashing = true;
    dashDepleted = false;

    return true;
}

// ダッシュ終了
void StaminaComponent::StopDash()
{
    isDashing = false;
}

// スタミナを消費
void StaminaComponent::Consume(float amount)
{
    currentStamina -= amount;

    // 0未満にならないようにする
    currentStamina = std::max(0.f, currentStamina);
}

// スタミナを最大まで回復
void StaminaComponent::RecoverAll()
{
    currentStamina = maxStamina;
}
