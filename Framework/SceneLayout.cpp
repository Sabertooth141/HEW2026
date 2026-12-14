#include <nlohmann/json.hpp>
#include <DirectXMath.h>
#include <fstream>
#include <cmath>
#include <filesystem>
#include <algorithm>//std::minを使うため

#include "SceneLayout.h"
#include "PrefabRegistry.h"
#include "Scene.h"
#include "PlayerController.h"
#include "SpeedBoostComponent.h"
#include "Rigidbody2DComponent.h"
#include "WarpComponent.h"
#include "StaminaComponent.h"
#include "StageAreaComponent.h"
#include "CameraController.h"
#include "CheckpointComponent.h"
#include "AccelerationDeviceComponent.h"
#include "ParticleSystemComponent.h"

namespace
{
	constexpr int LAYOUT_VERSION = 1;
	constexpr auto SCENE_DIR = "../../assets/scenes/";

	// 小数点以下 3 桁に丸めて保存する（0.1f が 0.10000000149011612 にならないように。Git の差分も読みやすくなる
	double Round3(float v)
	{
		return std::round(static_cast<double>(v) * 1000.0) / 1000.0;
	}

	nlohmann::ordered_json Float3ToJson(const DirectX::XMFLOAT3& v)
	{
		return nlohmann::ordered_json::array({ Round3(v.x), Round3(v.y), Round3(v.z) });
	}

	nlohmann::ordered_json Float2ToJson(const DirectX::XMFLOAT2& v)
	{
		return nlohmann::ordered_json::array({ Round3(v.x), Round3(v.y) });
	}

	bool JsonToFloat2(const nlohmann::ordered_json& json, DirectX::XMFLOAT2& out)
	{
		if (!json.is_array() || json.size() != 2 || !json[0].is_number() || !json[1].is_number())
		{
			return false;
		}

		out = { json[0].get<float>(), json[1].get<float>() };
		return true;
	}

	bool JsonToFloat3(const nlohmann::ordered_json& json, DirectX::XMFLOAT3& out)
	{
		if (!json.is_array() || json.size() != 3)
		{
			return false;
		}

		for (const nlohmann::ordered_json element : json)
		{
			if (!element.is_number())
			{
				return false;
			}
		}

		out = { json[0].get<float>(), json[1].get<float>(), json[2].get<float>() };
		return true;
	}
}

std::string SceneLayout::GetPath(const std::string& sceneName)
{
	return std::string(SCENE_DIR) + sceneName + ".json";
}

SceneLayout::Result SceneLayout::Save(const Scene& scene, const std::string& sceneName)
{
	Result result;

	nlohmann::ordered_json objects = nlohmann::ordered_json::array();
	for (const auto& objPtr : scene.GetObjects())
	{
		const GameObject& obj = *objPtr;

		if (!obj.IsLayoutObject() || scene.IsPendingDestroy(&obj))
		{
			continue;
		}

		const TransformComponent* transform = obj.GetTransform();
		const DirectX::XMFLOAT3 rot = transform->GetRotation();

		nlohmann::ordered_json entry;
		entry["prefab"] = obj.GetPrefabName();
		entry["name"] = obj.GetName();
		entry["position"] = Float3ToJson(transform->GetPosition());


		// プレイヤーの設定を保存する
		if (const PlayerController* player =
			obj.GetComponent<PlayerController>())
		{
			nlohmann::ordered_json playerSettings;

			// 移動速度を保存
			playerSettings["moveSpeed"] = Round3(player->moveSpeed);

			// プレイヤーの向きを保存
			playerSettings["isFacingRight"] = player->IsFacingRight();
			// スライディング中のコライダー高さを保存
			playerSettings["slideColliderHeight"] =Round3(player->slideColliderHeight);

			// スライディングの継続時間を保存
			playerSettings["slideDuration"] = Round3(player->slideDuration);

			// ジャンプ力を保存
			playerSettings["maxJumpHeight"] = Round3(player->maxJumpHeight);
			playerSettings["jumpToApexTime"] = Round3(player->jumpToApexTime);
			// 重力を保存
			if (const Rigidbody2DComponent* rb =
				obj.GetComponent<Rigidbody2DComponent>())
			{
				playerSettings["gravity"] = Round3(rb->GetGravity());
			}

			// 横慣性を保存
			playerSettings["horizontalInertia"] = Round3(player->horizontalInertia);

		// ダッシュ・壁・スライド設定を保存
playerSettings["dashSpeedMultiplier"] = Round3(player->dashSpeedMultiplier);
playerSettings["wallClimbSpeedMultiplier"] = Round3(player->wallClimbSpeedMultiplier);
playerSettings["WalllockedPower"] = Round3(player->WalllockedPower);
playerSettings["wallKickAngle"] = Round3(player->wallKickAngle);
playerSettings["slideSpeedMultiplier"] = Round3(player->slideSpeedMultiplier);
playerSettings["coyoteTime"] = Round3(player->coyoteTime);

playerSettings["maxFallSpeed"] = Round3(player->maxFallSpeed);

			// スタミナ設定を保存
			if (const StaminaComponent* stamina =
				obj.GetComponent<StaminaComponent>())
			{
				nlohmann::ordered_json staminaSettings;

				staminaSettings["maxStamina"] = Round3(stamina->maxStamina);
				staminaSettings["minimumDashStamina"] = Round3(stamina->minimumDashStamina);
				staminaSettings["minimumActivationAmount"] = Round3(stamina->minimumActivationAmount);
				staminaSettings["dashDrainPerSecond"] = Round3(stamina->dashDrainPerSecond);
				staminaSettings["recoveryPerSecond"] = Round3(stamina->recoveryPerSecond);
				staminaSettings["dashJumpDrainPerSecond"] =Round3(stamina->dashJumpDrainPerSecond);
				staminaSettings["wallKickCost"] = Round3(stamina->wallKickCost);
				staminaSettings["slideCost"] = Round3(stamina->slideCost);

				playerSettings["stamina"] = std::move(staminaSettings);

			}

			// 加速能力の設定を保存
			if (const SpeedBoostComponent* speedBoost =
				obj.GetComponent<SpeedBoostComponent>())
			{
				const SpeedBoostComponent::BoostAbility abilityList[] =
				{
					SpeedBoostComponent::BoostAbility::WallClimb,
					SpeedBoostComponent::BoostAbility::BreakWall,
					SpeedBoostComponent::BoostAbility::Dive,
					SpeedBoostComponent::BoostAbility::AirRun,
					SpeedBoostComponent::BoostAbility::LedgeHang
				};

				playerSettings["abilities"] =
					nlohmann::ordered_json::array();

				// 加速段階ごとの速度を保存
				playerSettings["speedIncreaseValues"] =
					nlohmann::ordered_json::array();

				for (int i = 1;
					i <= SpeedBoostComponent::MaxAbilityStack;
					++i)
				{
					playerSettings["speedIncreaseValues"].push_back(
						Round3(speedBoost->GetSpeedIncrease(i)));
				}

				// 1～3スタックの設定を保存
				for (int stack = 1;
					stack <= SpeedBoostComponent::MaxAbilityStack;
					++stack)
				{
					nlohmann::ordered_json stackAbilities =
						nlohmann::ordered_json::array();

					// 各能力のON/OFFを保存
					for (const auto ability : abilityList)
					{
						stackAbilities.push_back(
							speedBoost->IsAbilityEnabledForStack(
								stack, ability));
					}

					playerSettings["abilities"].push_back(
						std::move(stackAbilities));
				}
			}

			entry["playerSettings"] = std::move(playerSettings);
		}

		entry["rotation"] = Round3(DirectX::XMConvertToDegrees(rot.z));
		entry["scale"] = Float3ToJson(transform->GetScale());

		// コライダーの形はプレハブから変更したときだけ保存する
		if (const BoxCollider2D* col = obj.GetComponent<BoxCollider2D>(); col && col->IsShapeModified())
		{
			nlohmann::ordered_json collider;
			collider["halfExtents"] = Float2ToJson(col->GetHalfExtents());
			collider["offset"] = Float2ToJson(col->GetOffset());
			collider["ignoreTransformScale"] = col->IsIgnoringTransformScale();
			entry["collider"] = std::move(collider);

		}

		// ワープ先をシーンデータへ保存する。
		if (const WarpComponent* warp =
			obj.GetComponent<WarpComponent>())
		{
			nlohmann::ordered_json warpSettings;
			warpSettings["targetPosition"] =
				Float3ToJson(warp->GetTargetPosition());

			entry["warpSettings"] = std::move(warpSettings);
		}

		//ステージエリアごとのカメラ範囲を保存
		if (const StageAreaComponent* stageArea = obj.GetComponent<StageAreaComponent>())
		{
			nlohmann::ordered_json settings;

			settings["cameraLeftExtension"] = Round3(stageArea->GetCameraLeftExtension());
			settings["cameraRightExtension"] = Round3(stageArea->GetCameraRightExtension());
			settings["cameraBottomExtension"] = Round3(stageArea->GetCameraBottomExtension());
			settings["cameraTopExtension"] = Round3(stageArea->GetCameraTopExtension());

			entry["stageAreaSettings"] = std::move(settings);
		}

		// プレイヤーに付いているカメラ設定をシーンへ保存する。
		if (const CameraController* cameraController =
			obj.GetComponent<CameraController>())
		{
			nlohmann::ordered_json settings;

			settings["followSharpness"] =
				Round3(cameraController->GetFollowSharpness());

			settings["transitionDuration"] =
				Round3(cameraController->GetTransitionDuration());

			settings["gameplayViewRange"] = Round3(cameraController->GetGameplayViewRange());

			entry["cameraControllerSettings"] =
				std::move(settings);
		}

		if (const CheckpointComponent* checkpoint =obj.GetComponent<CheckpointComponent>())
		{
			nlohmann::ordered_json settings;
			settings["staminaRecoveryEnabled"] =checkpoint->IsStaminaRecoveryEnabled();

			entry["checkpointSettings"] =std::move(settings);
		}

		if (const AccelerationDeviceComponent* device =obj.GetComponent<AccelerationDeviceComponent>())
		{
			nlohmann::ordered_json settings;
			settings["staminaRecoveryEnabled"] =device->IsStaminaRecoveryEnabled();

			entry["accelerationDeviceSettings"] =std::move(settings);
		}

		// only the asset name: every particle setting lives in assets/particles/<asset>.json
		if (const ParticleSystemComponent* particleSystem = obj.GetComponent<ParticleSystemComponent>())
		{
			nlohmann::ordered_json settings;
			settings["asset"] = particleSystem->GetAssetName();

			entry["particleSettings"] = std::move(settings);
		}

		objects.push_back(std::move(entry));
	}

	std::string text = "{\n";
	text += " \"version\": " + std::to_string(LAYOUT_VERSION) + ",\n";
	text += " \"scene\": " + nlohmann::ordered_json(sceneName).dump() + ",\n";
	text += " \"objects\": [\n";
	for (size_t i = 0; i < objects.size(); i++)
	{
		text += "  " + objects[i].dump();
		if (i + 1 < objects.size())
		{
			text += ",\n";
		}
		else
		{
			text += "\n";
		}
	}
	text += "  ]\n}\n";

	const std::filesystem::path path = GetPath(sceneName);
	std::error_code errCode;
	std::filesystem::create_directories(path.parent_path(), errCode);

	std::filesystem::path tempPath = path;
	tempPath += ".tmp";
	{
		std::ofstream out(tempPath, std::ios::binary | std::ios::trunc);
		if (!out)
		{
			result.valid = false;
			result.message = "保存失敗：" + path.string() + "を開けません";
			return result;
		}
		out << text;
		if (!out)
		{
			result.valid = false;
			result.message = "保存失敗：書き込みエラー";
			return result;
		}
	}
	std::filesystem::rename(tempPath, path, errCode);
	if (errCode)
	{
		std::filesystem::remove(tempPath, errCode);
		result.valid = false;
		result.message = "保存失敗：" + path.string() + " を置き換えられません";
		return result;
	}

	result.fileFound = true;
	result.objectCount = static_cast<int>(objects.size());
	result.message = "保存しました：" + std::to_string(result.objectCount) + " 個 → " + path.string();
	return result;
}

SceneLayout::Result SceneLayout::Load(Scene& scene, const std::string& sceneName)
{
	Result result;
	const std::filesystem::path path = GetPath(sceneName);

	std::error_code errCode;
	if (!std::filesystem::exists(path, errCode))
	{
		result.message = "シーンJSONなし(" + path.string() + ")";
		return result;
	}

	result.fileFound = true;
	std::ifstream in(path, std::ios::binary);
	const nlohmann::ordered_json root = nlohmann::ordered_json::parse(in, nullptr, false, true);
	if (root.is_discarded() || !root.is_object())
	{
		result.valid = false;
		result.message = "読み込み失敗：JSON の形式が不正です（" + path.string() + "）";
		return result;
	}

	const auto objectsIt = root.find("objects"); // iterator
	if (objectsIt == root.end() || !objectsIt->is_array())
	{
		result.valid = false;
		result.message = "読み込み失敗：\"objects\" 配列がありません";
		return result;
	}

	const PrefabRegistry& registry = PrefabRegistry::Instance();
	for (const nlohmann::ordered_json& entry : *objectsIt)
	{
		if (!entry.is_object())
		{
			result.skippedCount += 1;
			continue;
		}

		const auto prefabIt = entry.find("prefab");
		if (prefabIt == entry.end() || !prefabIt->is_string())
		{
			result.skippedCount += 1;
			continue;
		}

		// 未登録のプレハブ（名前変更・削除された等）は assert させずに飛ばす
		const std::string prefab = prefabIt->get<std::string>();
		if (!registry.Find(prefab))
		{
			result.skippedCount += 1;
			continue;
		}

		DirectX::XMFLOAT3 pos = { 0.f, 0.f, 1.f };
		if (const auto it = entry.find("position"); it != entry.end())
		{
			JsonToFloat3(*it, pos);
		}

		GameObject* obj = scene.InstantiateAsLayout(prefab, pos);
		if (!obj)
		{
			result.skippedCount += 1;
			continue;
		}

		if (const auto it = entry.find("name"); it != entry.end() && it->is_string())
		{
			obj->SetName(it->get<std::string>());
		}

		TransformComponent* transform = obj->GetTransform();
		if (const auto it = entry.find("rotation"); it != entry.end() && it->is_number())
		{
			DirectX::XMFLOAT3 rot = transform->GetRotation();
			rot.z = DirectX::XMConvertToRadians(it->get<float>());
			transform->SetRotation(rot);
		}

		DirectX::XMFLOAT3 scale;
		if (const auto it = entry.find("scale"); it != entry.end() && JsonToFloat3(*it, scale))
		{
			transform->SetScale(scale);
		}

		// コライダーの形（保存されているときだけ）
		if (const auto colliderIt = entry.find("collider"); colliderIt != entry.end() && colliderIt->is_object())
		{
			if (BoxCollider2D* col = obj->GetComponent<BoxCollider2D>())
			{
				DirectX::XMFLOAT2 value;
				if (const auto it = colliderIt->find("halfExtents"); it != colliderIt->end() && JsonToFloat2(*it, value))
				{
					col->SetHalfExtents(value);
				}

				if (const auto it = colliderIt->find("offset"); it != colliderIt->end() && JsonToFloat2(*it, value))
				{
					col->SetOffset(value);
				}

				if (const auto it = colliderIt->find("ignoreTransformScale");
					it != colliderIt->end() && it->is_boolean())
				{
					col->SetIgnoreTransformScale(it->get<bool>());
				}

				// 慣性モーメントはコライダーの大きさから計算されるので更新しておく
				if (auto* rb = obj->GetComponent<Rigidbody2DComponent>())
				{
					rb->SetInertia(col->ComputeInertia(rb->GetMass()));
				}
			}
		}


		// 保存されているプレイヤー設定を読み込む
		const auto playerSettingsIt = entry.find("playerSettings");

		if (playerSettingsIt != entry.end() &&
			playerSettingsIt->is_object())
		{
			if (PlayerController* player =
				obj->GetComponent<PlayerController>())
			{
				// 移動速度を復元
				const auto speedIt =
					playerSettingsIt->find("moveSpeed");

				if (speedIt != playerSettingsIt->end() &&
					speedIt->is_number())
				{
					player->moveSpeed = speedIt->get<float>();
				}


				// プレイヤーの向きを読み込み
				const auto facingIt =
					playerSettingsIt->find("isFacingRight");

				if (facingIt != playerSettingsIt->end() &&
					facingIt->is_boolean())
				{
					player->SetFacingRight(facingIt->get<bool>());
				}
				// スライディング中のコライダー高さを復元
				const auto slideColliderHeightIt =
					playerSettingsIt->find("slideColliderHeight");

				if (slideColliderHeightIt != playerSettingsIt->end() &&
					slideColliderHeightIt->is_number())
				{
					player->slideColliderHeight =
						slideColliderHeightIt->get<float>();
				}

				// スライディングの継続時間を復元
				const auto slideDurationIt =
					playerSettingsIt->find("slideDuration");

				if (slideDurationIt != playerSettingsIt->end() &&
					slideDurationIt->is_number())
				{
					player->slideDuration =
						slideDurationIt->get<float>();
				}

				// 最大ジャンプ高度を復元
				const auto maxJumpHeightIt =
					playerSettingsIt->find("maxJumpHeight");

				if (maxJumpHeightIt != playerSettingsIt->end() &&
					maxJumpHeightIt->is_number())
				{
					player->maxJumpHeight =
						maxJumpHeightIt->get<float>();
				}

				// 最高地点までの時間を復元
				const auto jumpToApexTimeIt =
					playerSettingsIt->find("jumpToApexTime");

				if (jumpToApexTimeIt != playerSettingsIt->end() &&
					jumpToApexTimeIt->is_number())
				{
					player->jumpToApexTime =
						jumpToApexTimeIt->get<float>();
				}

				// 読み込んだ設定からジャンプ速度と重力を再計算
				player->UpdateJumpSettings();
				
				// 保存されていた重力を復元
				const auto gravityIt = playerSettingsIt->find("gravity");

				if (gravityIt != playerSettingsIt->end() &&
					gravityIt->is_number())
				{
					if (Rigidbody2DComponent* rb =
						obj->GetComponent<Rigidbody2DComponent>())
					{
						rb->SetGravity(gravityIt->get<float>());
					}
				}

				// 加速能力の設定を復元
				if (SpeedBoostComponent* speedBoost =
					obj->GetComponent<SpeedBoostComponent>())
				{

					// 加速段階ごとの速度を復元
					const auto speedValuesIt =
						playerSettingsIt->find("speedIncreaseValues");

					if (speedValuesIt != playerSettingsIt->end() &&
						speedValuesIt->is_array())
					{
						const int count = std::min(
							static_cast<int>(speedValuesIt->size()),
							SpeedBoostComponent::MaxAbilityStack);

						for (int i = 0; i < count; ++i)
						{
							if ((*speedValuesIt)[i].is_number())
							{
								speedBoost->SetSpeedIncrease(
									i + 1,
									(*speedValuesIt)[i].get<float>());
							}
						}
					}


					const SpeedBoostComponent::BoostAbility abilityList[] =
					{
						SpeedBoostComponent::BoostAbility::WallClimb,
						SpeedBoostComponent::BoostAbility::BreakWall,
						SpeedBoostComponent::BoostAbility::Dive,
						SpeedBoostComponent::BoostAbility::AirRun,
						SpeedBoostComponent::BoostAbility::LedgeHang
					};


					const auto abilitiesIt =
						playerSettingsIt->find("abilities");

					if (abilitiesIt != playerSettingsIt->end() &&
						abilitiesIt->is_array() &&
						abilitiesIt->size() >=
						SpeedBoostComponent::MaxAbilityStack)
					{
						// 1～3スタックの設定を復元
						for (int stackIndex = 0;
							stackIndex < SpeedBoostComponent::MaxAbilityStack;
							++stackIndex)
						{
							const auto& stackAbilities =
								(*abilitiesIt)[stackIndex];

							if (!stackAbilities.is_array() ||
								stackAbilities.size() < 4)
							{
								continue;
							}

							// 各能力のON/OFFを復元
							for (int abilityIndex = 0;
								abilityIndex < 5 &&
								abilityIndex < static_cast<int>(stackAbilities.size());
								++abilityIndex)
							{
								if (stackAbilities[abilityIndex].is_boolean())
								{
									speedBoost->SetAbilityEnabled(
										stackIndex + 1,
										abilityList[abilityIndex],
										stackAbilities[abilityIndex].get<bool>());
								}
							}
						}
					}

				}
				// 横慣性を復元
				const auto inertiaIt =
					playerSettingsIt->find("horizontalInertia");

				if (inertiaIt != playerSettingsIt->end() &&
					inertiaIt->is_number())
				{
					player->horizontalInertia =
						inertiaIt->get<float>();
				}
				// ダッシュ・壁・スライド設定を復元
				const auto dashMultiplierIt =
					playerSettingsIt->find("dashSpeedMultiplier");

				if (dashMultiplierIt != playerSettingsIt->end() &&
					dashMultiplierIt->is_number())
				{
					player->dashSpeedMultiplier = dashMultiplierIt->get<float>();
				}

				// 壁登り速度倍率を復元
				const auto wallClimbMultiplierIt =
					playerSettingsIt->find("wallClimbSpeedMultiplier");

				if (wallClimbMultiplierIt != playerSettingsIt->end() &&
					wallClimbMultiplierIt->is_number())
				{
					player->wallClimbSpeedMultiplier =
						wallClimbMultiplierIt->get<float>();
				}

				const auto wallKickPowerIt =
					playerSettingsIt->find("WalllockedPower");

				if (wallKickPowerIt != playerSettingsIt->end() &&
					wallKickPowerIt->is_number())
				{
					player->WalllockedPower = wallKickPowerIt->get<float>();
				}
				// 壁キック角度を復元
				const auto wallKickAngleIt =
					playerSettingsIt->find("wallKickAngle");

				if (wallKickAngleIt != playerSettingsIt->end() &&
					wallKickAngleIt->is_number())
				{
					player->wallKickAngle =
						wallKickAngleIt->get<float>();
				}

				const auto slideSpeedIt =
					playerSettingsIt->find("slideSpeed");

				if (slideSpeedIt != playerSettingsIt->end() &&
					slideSpeedIt->is_number())
				{
					player->slideSpeed = slideSpeedIt->get<float>();
				}

				// スライディング速度倍率を復元
				const auto slideSpeedMultiplierIt =
					playerSettingsIt->find("slideSpeedMultiplier");

				if (slideSpeedMultiplierIt != playerSettingsIt->end() &&
					slideSpeedMultiplierIt->is_number())
				{
					player->slideSpeedMultiplier =
						slideSpeedMultiplierIt->get<float>();
				}

				const auto coyoteTimeIt =
					playerSettingsIt->find("coyoteTime");

				if (coyoteTimeIt != playerSettingsIt->end() &&
					coyoteTimeIt->is_number())
				{
					player->coyoteTime = coyoteTimeIt->get<float>();
				}

				const auto maxFallSpeedIt =
					playerSettingsIt->find("maxFallSpeed");

				if (maxFallSpeedIt != playerSettingsIt->end() &&
					maxFallSpeedIt->is_number())
				{
					player->maxFallSpeed = maxFallSpeedIt->get<float>();
				}


				// スタミナ設定を復元
				const auto staminaSettingsIt =
					playerSettingsIt->find("stamina");

				if (staminaSettingsIt != playerSettingsIt->end() &&
					staminaSettingsIt->is_object())
				{
					if (StaminaComponent* stamina =
						obj->GetComponent<StaminaComponent>())
					{
						const auto& settings = *staminaSettingsIt;

						if (settings.contains("maxStamina") &&
							settings["maxStamina"].is_number())
							stamina->maxStamina = settings["maxStamina"].get<float>();

						if (settings.contains("minimumDashStamina") &&
							settings["minimumDashStamina"].is_number())
							stamina->minimumDashStamina = settings["minimumDashStamina"].get<float>();

						if (settings.contains("minimumActivationAmount") &&
							settings["minimumActivationAmount"].is_number())
							stamina->minimumActivationAmount = settings["minimumActivationAmount"].get<float>();

						if (settings.contains("dashDrainPerSecond") &&
							settings["dashDrainPerSecond"].is_number())
							stamina->dashDrainPerSecond = settings["dashDrainPerSecond"].get<float>();

						if (settings.contains("recoveryPerSecond") &&
							settings["recoveryPerSecond"].is_number())
							stamina->recoveryPerSecond = settings["recoveryPerSecond"].get<float>();

						if (settings.contains("dashJumpDrainPerSecond") &&
							settings["dashJumpDrainPerSecond"].is_number())
							stamina->dashJumpDrainPerSecond =
							settings["dashJumpDrainPerSecond"].get<float>();

						if (settings.contains("wallKickCost") &&
							settings["wallKickCost"].is_number())
							stamina->wallKickCost = settings["wallKickCost"].get<float>();

						if (settings.contains("slideCost") &&
							settings["slideCost"].is_number())
							stamina->slideCost = settings["slideCost"].get<float>();
					}
				}

			}
		}

		// 保存されたワープ先を復元する。
		const auto warpSettingsIt = entry.find("warpSettings");

		if (warpSettingsIt != entry.end() &&
			warpSettingsIt->is_object())
		{
			if (WarpComponent* warp =
				obj->GetComponent<WarpComponent>())
			{
				const auto targetIt =
					warpSettingsIt->find("targetPosition");

				DirectX::XMFLOAT3 targetPosition;

				if (targetIt != warpSettingsIt->end() &&
					JsonToFloat3(*targetIt, targetPosition))
				{
					warp->SetTargetPosition(targetPosition);
				}
			}
		}

		//保存済みのカメラ範囲をステージエリアへ
		const auto stageAreaSettingIt = entry.find("stageAreaSettings");

		if (stageAreaSettingIt != entry.end() && stageAreaSettingIt->is_object())
		{
			if (StageAreaComponent* stageArea = obj->GetComponent<StageAreaComponent>())
			{
				float left = stageArea->GetCameraLeftExtension();
				float right = stageArea->GetCameraRightExtension();
				float bottom = stageArea->GetCameraBottomExtension();
				float top = stageArea->GetCameraTopExtension();

				const auto readNumber = [&](const char* key, float& value)
				{
					const auto it = stageAreaSettingIt->find(key);

					if (it != stageAreaSettingIt->end() && it->is_number())
					{
						value = it->get<float>();
					}
				};

				readNumber("cameraLeftExtension", left);
				readNumber("cameraRightExtension", right);
				readNumber("cameraBottomExtension", bottom);
				readNumber("cameraTopExtension", top);

				stageArea->SetCameraExtensions(left, right, bottom, top);
			}
		}

		// 保存済みのカメラ設定をプレイヤーへ戻す。
		const auto cameraSettingsIt =
			entry.find("cameraControllerSettings");

		if (cameraSettingsIt != entry.end() &&
			cameraSettingsIt->is_object())
		{
			if (CameraController* cameraController =
				obj->GetComponent<CameraController>())
			{
				float followSharpness =
					cameraController->GetFollowSharpness();

				float transitionDuration =
					cameraController->GetTransitionDuration();

				float viewRange = cameraController->GetGameplayViewRange();

				const auto readNumber =
					[&](const char* key, float& value)
					{
						const auto it = cameraSettingsIt->find(key);

						if (it != cameraSettingsIt->end() &&
							it->is_number())
						{
							value = it->get<float>();
						}
					};

				readNumber("followSharpness", followSharpness);
				readNumber("transitionDuration", transitionDuration);
				readNumber("gameplayViewRange", viewRange);

				cameraController->SetFollowSharpness(followSharpness);
				cameraController->SetTransitionDuration(transitionDuration);
				cameraController->SetGameplayViewRange(viewRange);
			}
		}

		const auto checkpointSettingsIt =entry.find("checkpointSettings");

		if (checkpointSettingsIt != entry.end() &&checkpointSettingsIt->is_object())
		{
			if (CheckpointComponent* checkpoint =obj->GetComponent<CheckpointComponent>())
			{
				const auto recoveryIt =checkpointSettingsIt->find("staminaRecoveryEnabled");

				if (recoveryIt != checkpointSettingsIt->end() &&recoveryIt->is_boolean())
				{
					checkpoint->SetStaminaRecoveryEnabled(recoveryIt->get<bool>());
				}
			}
		}

		const auto accelerationSettingsIt =entry.find("accelerationDeviceSettings");

		if (accelerationSettingsIt != entry.end() &&accelerationSettingsIt->is_object())
		{
			if (AccelerationDeviceComponent* device =obj->GetComponent<AccelerationDeviceComponent>())
			{
				const auto recoveryIt =accelerationSettingsIt->find("staminaRecoveryEnabled");

				if (recoveryIt != accelerationSettingsIt->end() &&recoveryIt->is_boolean())
				{
					device->SetStaminaRecoveryEnabled(recoveryIt->get<bool>());
				}
			}
		}

		// a Particle System can also be added in the editor to objects whose prefab has none
		if (const auto particleIt = entry.find("particleSettings"); particleIt != entry.end() && particleIt->is_object())
		{
			std::string asset;
			if (const auto assetIt = particleIt->find("asset"); assetIt != particleIt->end() && assetIt->is_string())
			{
				asset = assetIt->get<std::string>();
			}

			if (ParticleSystemComponent* particleSystem = obj->GetComponent<ParticleSystemComponent>())
			{
				particleSystem->SetAsset(asset);
			}
			else
			{
				obj->AddComponent<ParticleSystemComponent>(asset);
			}
		}

		result.objectCount += 1;
	}

	result.message = "読み込み：" + std::to_string(result.objectCount) + "　個";
	if (result.skippedCount > 0)
	{
		result.message += "（" + std::to_string(result.skippedCount) + "　個スキップ：未登録プレハブ）";
	}
	return result;
}