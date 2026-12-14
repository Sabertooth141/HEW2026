#include "ParticleEditorWindow.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cfloat>
#include <cstdint>
#include <cstring>
#include <iterator>

#include "GameObject.h"
#include "ParticleSystemComponent.h"
#include "ParticleSystemManager.h"
#include "Scene.h"
#include "TransformComponent.h"

namespace
{
	constexpr float pi = 3.14159265f;
	constexpr float degToRad = pi / 180.f;
	constexpr float labelWidth = -150.f; // room for the labels on the right

	constexpr const char* simulationSpaceNames[] = { "ローカル", "ワールド" };
	constexpr const char* stopActionNames[] = { "なし", "削除（Destroy）" };
	constexpr const char* shapeTypeNames[] = { "点（Point）", "円（Circle）", "コーン（Cone）", "ボックス（Box）", "線（Edge）" };
	constexpr const char* collisionModeNames[] = { "跳ね返る（火花向け）", "広がって消える（ほこり向け）", "すぐ消える" };
	constexpr const char* renderShapeNames[] = { "四角", "円" };
	constexpr const char* renderModeNames[] = { "ビルボード", "速度方向に伸ばす" };
	constexpr const char* sheetModeNames[] = { "寿命全体で再生", "ランダムなフレーム" };

	struct LayerOption
	{
		const char* name;
		RenderLayer layer;
	};

	constexpr LayerOption layerOptions[] = {
		{ "BackGround", RenderLayer::BackGround },
		{ "Default", RenderLayer::Default },
		{ "Player", RenderLayer::Player },
		{ "ForeGround", RenderLayer::ForeGround },
		{ "UI", RenderLayer::UI },
	};

	void HelpTooltip(const char* text)
	{
		if (ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("%s", text);
		}
	}

	template <typename E, size_t N>
	bool EnumCombo(const char* label, E& value, const char* const (&names)[N])
	{
		int index = static_cast<int>(value);
		if (ImGui::Combo(label, &index, names, static_cast<int>(N)))
		{
			value = static_cast<E>(index);
			return true;
		}
		return false;
	}

	// Unity's MinMaxCurve dropdown, reduced to "Constant" / "Random Between Two Constants".
	// The small C / R button switches the mode.
	bool MinMaxField(const char* label, MinMaxFloat& value, const float speed, const float minValue,
		const float maxValue, const char* format = "%.2f")
	{
		ImGui::PushID(label);
		bool changed = false;

		const float buttonWidth = ImGui::GetFrameHeight();
		const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
		ImGui::SetNextItemWidth(std::max(ImGui::CalcItemWidth() - buttonWidth - spacing, 40.f));

		if (value.isRandom)
		{
			changed |= ImGui::DragFloat2("##value", &value.min, speed, minValue, maxValue, format);
		}
		else
		{
			if (ImGui::DragFloat("##value", &value.min, speed, minValue, maxValue, format))
			{
				value.max = value.min;
				changed = true;
			}
		}

		ImGui::SameLine(0.f, spacing);
		if (ImGui::Button(value.isRandom ? "R" : "C", { buttonWidth, 0.f }))
		{
			value.isRandom = !value.isRandom;
			if (!value.isRandom)
			{
				value.max = value.min;
			}
			changed = true;
		}
		HelpTooltip("C：定数\nR：2つの定数の間でランダム");

		ImGui::SameLine(0.f, spacing);
		ImGui::TextUnformatted(label);

		ImGui::PopID();
		return changed;
	}

	// checkbox + collapsing header, like a Unity module title. Returns true when open.
	// unityName is shown on hover so the module can be looked up in Unity's docs.
	bool ModuleHeader(const char* label, bool* enabled, const bool defaultOpen = false, const char* unityName = nullptr)
	{
		ImGui::PushID(label);
		if (enabled)
		{
			ImGui::Checkbox("##enabled", enabled);
			ImGui::SameLine();
		}
		const bool open = ImGui::CollapsingHeader(label, defaultOpen ? ImGuiTreeNodeFlags_DefaultOpen : 0);
		if (unityName && ImGui::IsItemHovered())
		{
			ImGui::SetTooltip("Unity：%s", unityName);
		}
		ImGui::PopID();
		return open;
	}

	// ---------------------------------------------------------------------
	// curve editor: drag keys, double-click to add, right-click to remove
	// ---------------------------------------------------------------------
	bool CurveEditor(const char* id, ParticleCurve& curve, const float minValue, float maxValue)
	{
		ImGui::PushID(id);
		bool changed = false;

		ImGuiStorage* storage = ImGui::GetStateStorage();
		const ImGuiID selectedId = ImGui::GetID("selected");
		const ImGuiID draggingId = ImGui::GetID("dragging");
		int selected = storage->GetInt(selectedId, -1);
		int dragging = storage->GetInt(draggingId, -1);

		// show values above 1 too (size curves can grow)
		for (const auto& key : curve.keys)
		{
			maxValue = std::max(maxValue, key.value);
		}
		const float range = std::max(maxValue - minValue, 0.0001f);

		const ImVec2 size = { std::max(ImGui::GetContentRegionAvail().x, 100.f), 90.f };
		const ImVec2 origin = ImGui::GetCursorScreenPos();
		ImGui::InvisibleButton("##canvas", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
		const bool hovered = ImGui::IsItemHovered();
		const bool active = ImGui::IsItemActive();

		const auto toScreen = [&](const float t, const float v)
			{
				return ImVec2{ origin.x + t * size.x, origin.y + (1.f - (v - minValue) / range) * size.y };
			};
		const auto toCurve = [&](const ImVec2 p)
			{
				return ImVec2{
					std::clamp((p.x - origin.x) / size.x, 0.f, 1.f),
					minValue + (1.f - (p.y - origin.y) / size.y) * range
				};
			};

		ImDrawList* draw = ImGui::GetWindowDrawList();
		draw->AddRectFilled(origin, { origin.x + size.x, origin.y + size.y }, IM_COL32(30, 30, 34, 255));
		for (int i = 1; i < 4; i++)
		{
			const float x = origin.x + size.x * static_cast<float>(i) / 4.f;
			const float y = origin.y + size.y * static_cast<float>(i) / 4.f;
			draw->AddLine({ x, origin.y }, { x, origin.y + size.y }, IM_COL32(60, 60, 66, 255));
			draw->AddLine({ origin.x, y }, { origin.x + size.x, y }, IM_COL32(60, 60, 66, 255));
		}

		// the curve itself
		ImVec2 previous = toScreen(0.f, curve.Evaluate(0.f));
		for (int i = 1; i <= 64; i++)
		{
			const float t = static_cast<float>(i) / 64.f;
			const ImVec2 point = toScreen(t, curve.Evaluate(t));
			draw->AddLine(previous, point, IM_COL32(110, 200, 255, 255), 2.f);
			previous = point;
		}

		// key under the mouse
		const ImVec2 mouse = ImGui::GetIO().MousePos;
		int hoveredKey = -1;
		for (int i = 0; i < static_cast<int>(curve.keys.size()); i++)
		{
			const ImVec2 p = toScreen(curve.keys[i].time, curve.keys[i].value);
			if (std::abs(p.x - mouse.x) < 6.f && std::abs(p.y - mouse.y) < 6.f)
			{
				hoveredKey = i;
			}
		}

		if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
		{
			dragging = hoveredKey;
			if (hoveredKey >= 0)
			{
				selected = hoveredKey;
			}
		}

		if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && hoveredKey < 0 &&
			static_cast<int>(curve.keys.size()) < ParticleCurve::maxKeys)
		{
			const ImVec2 value = toCurve(mouse);
			curve.keys.push_back({ value.x, std::max(value.y, minValue) });
			curve.Normalize();
			changed = true;
		}

		if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && hoveredKey >= 0 && curve.keys.size() > 1)
		{
			curve.keys.erase(curve.keys.begin() + hoveredKey);
			selected = -1;
			dragging = -1;
			changed = true;
		}

		if (active && dragging >= 0 && dragging < static_cast<int>(curve.keys.size()) &&
			ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.f))
		{
			// keys may not cross their neighbours, so the indices stay valid while dragging
			const ImVec2 value = toCurve(mouse);
			const float lo = dragging > 0 ? curve.keys[dragging - 1].time : 0.f;
			const float hi = dragging + 1 < static_cast<int>(curve.keys.size()) ? curve.keys[dragging + 1].time : 1.f;
			curve.keys[dragging].time = std::clamp(value.x, lo, hi);
			curve.keys[dragging].value = std::max(value.y, minValue);
			changed = true;
		}

		if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
		{
			dragging = -1;
		}

		for (int i = 0; i < static_cast<int>(curve.keys.size()); i++)
		{
			const ImVec2 p = toScreen(curve.keys[i].time, curve.keys[i].value);
			const ImU32 color = i == selected ? IM_COL32(255, 210, 80, 255)
				: (i == hoveredKey ? IM_COL32(255, 255, 255, 255) : IM_COL32(180, 180, 190, 255));
			draw->AddCircleFilled(p, 4.5f, color);
		}

		draw->AddText({ origin.x + 4.f, origin.y + 2.f }, IM_COL32(140, 140, 150, 255),
			"ダブルクリック：追加  右クリック：削除");

		// numeric edit of the selected key
		if (selected >= 0 && selected < static_cast<int>(curve.keys.size()))
		{
			ImGui::SetNextItemWidth(ImGui::CalcItemWidth());
			float values[2] = { curve.keys[selected].time, curve.keys[selected].value };
			if (ImGui::DragFloat2("キー（時間, 値）", values, 0.01f))
			{
				curve.keys[selected].time = std::clamp(values[0], 0.f, 1.f);
				curve.keys[selected].value = std::max(values[1], minValue);
				curve.Normalize();
				changed = true;
			}
		}

		// presets
		if (ImGui::SmallButton("1"))
		{
			curve = ParticleCurve::Constant(1.f);
			changed = true;
		}
		ImGui::SameLine();
		if (ImGui::SmallButton("1->0"))
		{
			curve = ParticleCurve::Linear(1.f, 0.f);
			changed = true;
		}
		ImGui::SameLine();
		if (ImGui::SmallButton("0->1"))
		{
			curve = ParticleCurve::Linear(0.f, 1.f);
			changed = true;
		}
		ImGui::SameLine();
		if (ImGui::SmallButton("イーズアウト"))
		{
			curve.keys = { { 0.f, 1.f }, { 0.5f, 0.75f }, { 0.8f, 0.35f }, { 1.f, 0.f } };
			changed = true;
		}
		ImGui::SameLine();
		if (ImGui::SmallButton("後半から"))
		{
			curve.keys = { { 0.f, 0.f }, { 0.5f, 0.f }, { 1.f, 1.f } };
			changed = true;
		}

		if (changed)
		{
			selected = std::min(selected, static_cast<int>(curve.keys.size()) - 1);
		}

		storage->SetInt(selectedId, selected);
		storage->SetInt(draggingId, dragging);
		ImGui::PopID();
		return changed;
	}

	// ---------------------------------------------------------------------
	// gradient editor: color bar + key markers
	// ---------------------------------------------------------------------
	bool GradientEditor(const char* id, ParticleGradient& gradient)
	{
		ImGui::PushID(id);
		bool changed = false;

		ImGuiStorage* storage = ImGui::GetStateStorage();
		const ImGuiID selectedId = ImGui::GetID("selected");
		const ImGuiID draggingId = ImGui::GetID("dragging");
		int selected = storage->GetInt(selectedId, 0);
		int dragging = storage->GetInt(draggingId, -1);

		const float barHeight = 22.f;
		const float markerHeight = 10.f;
		const ImVec2 size = { std::max(ImGui::GetContentRegionAvail().x, 100.f), barHeight + markerHeight };
		const ImVec2 origin = ImGui::GetCursorScreenPos();
		ImGui::InvisibleButton("##gradient", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
		const bool hovered = ImGui::IsItemHovered();
		const bool active = ImGui::IsItemActive();

		ImDrawList* draw = ImGui::GetWindowDrawList();

		// checkerboard so alpha is visible
		const float cell = barHeight * 0.5f;
		for (float x = 0.f; x < size.x; x += cell)
		{
			for (int row = 0; row < 2; row++)
			{
				const bool dark = (static_cast<int>(x / cell) + row) % 2 == 0;
				const ImVec2 a = { origin.x + x, origin.y + cell * static_cast<float>(row) };
				draw->AddRectFilled(a, { std::min(a.x + cell, origin.x + size.x), a.y + cell },
					dark ? IM_COL32(90, 90, 90, 255) : IM_COL32(150, 150, 150, 255));
			}
		}

		// bar, drawn as many thin slices so every key shows
		const int slices = 48;
		for (int i = 0; i < slices; i++)
		{
			const float t0 = static_cast<float>(i) / slices;
			const float t1 = static_cast<float>(i + 1) / slices;
			const DirectX::XMFLOAT4 c0 = gradient.Evaluate(t0);
			const DirectX::XMFLOAT4 c1 = gradient.Evaluate(t1);
			const ImU32 col0 = ImGui::ColorConvertFloat4ToU32({ c0.x, c0.y, c0.z, c0.w });
			const ImU32 col1 = ImGui::ColorConvertFloat4ToU32({ c1.x, c1.y, c1.z, c1.w });
			draw->AddRectFilledMultiColor({ origin.x + size.x * t0, origin.y }, { origin.x + size.x * t1, origin.y + barHeight },
				col0, col1, col1, col0);
		}
		draw->AddRect(origin, { origin.x + size.x, origin.y + barHeight }, IM_COL32(20, 20, 20, 255));

		const ImVec2 mouse = ImGui::GetIO().MousePos;
		int hoveredKey = -1;
		for (int i = 0; i < static_cast<int>(gradient.keys.size()); i++)
		{
			const float x = origin.x + gradient.keys[i].time * size.x;
			if (std::abs(x - mouse.x) < 6.f && mouse.y >= origin.y && mouse.y <= origin.y + size.y)
			{
				hoveredKey = i;
			}
		}

		if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
		{
			dragging = hoveredKey;
			if (hoveredKey >= 0)
			{
				selected = hoveredKey;
			}
		}

		if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && hoveredKey < 0 &&
			static_cast<int>(gradient.keys.size()) < ParticleGradient::maxKeys)
		{
			const float t = std::clamp((mouse.x - origin.x) / size.x, 0.f, 1.f);
			gradient.keys.push_back({ t, gradient.Evaluate(t) });
			gradient.Normalize();
			for (int i = 0; i < static_cast<int>(gradient.keys.size()); i++)
			{
				if (gradient.keys[i].time == t)
				{
					selected = i;
				}
			}
			changed = true;
		}

		if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && hoveredKey >= 0 && gradient.keys.size() > 1)
		{
			gradient.keys.erase(gradient.keys.begin() + hoveredKey);
			selected = 0;
			dragging = -1;
			changed = true;
		}

		if (active && dragging >= 0 && dragging < static_cast<int>(gradient.keys.size()) &&
			ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.f))
		{
			const float lo = dragging > 0 ? gradient.keys[dragging - 1].time : 0.f;
			const float hi = dragging + 1 < static_cast<int>(gradient.keys.size()) ? gradient.keys[dragging + 1].time : 1.f;
			gradient.keys[dragging].time = std::clamp((mouse.x - origin.x) / size.x, lo, hi);
			changed = true;
		}

		if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
		{
			dragging = -1;
		}

		selected = std::clamp(selected, 0, static_cast<int>(gradient.keys.size()) - 1);

		for (int i = 0; i < static_cast<int>(gradient.keys.size()); i++)
		{
			const float x = origin.x + gradient.keys[i].time * size.x;
			const float top = origin.y + barHeight;
			const DirectX::XMFLOAT4 c = gradient.keys[i].color;
			draw->AddTriangleFilled({ x, top }, { x - 5.f, top + markerHeight }, { x + 5.f, top + markerHeight },
				ImGui::ColorConvertFloat4ToU32({ c.x, c.y, c.z, 1.f }));
			draw->AddTriangle({ x, top }, { x - 5.f, top + markerHeight }, { x + 5.f, top + markerHeight },
				i == selected ? IM_COL32(255, 210, 80, 255) : IM_COL32(20, 20, 20, 255), i == selected ? 2.f : 1.f);
		}

		if (!gradient.keys.empty())
		{
			auto& key = gradient.keys[selected];
			ImGui::SetNextItemWidth(ImGui::CalcItemWidth());
			changed |= ImGui::ColorEdit4("キーの色", &key.color.x, ImGuiColorEditFlags_AlphaBar);
			ImGui::SetNextItemWidth(ImGui::CalcItemWidth());
			if (ImGui::SliderFloat("キーの位置", &key.time, 0.f, 1.f, "%.2f"))
			{
				const float lo = selected > 0 ? gradient.keys[selected - 1].time : 0.f;
				const float hi = selected + 1 < static_cast<int>(gradient.keys.size()) ? gradient.keys[selected + 1].time : 1.f;
				key.time = std::clamp(key.time, lo, hi);
				changed = true;
			}
		}
		ImGui::TextDisabled("バーをダブルクリック：キー追加  マーカーを右クリック：削除");

		storage->SetInt(selectedId, selected);
		storage->SetInt(draggingId, dragging);
		ImGui::PopID();
		return changed;
	}

	ImU32 GizmoColor()
	{
		return IM_COL32(120, 220, 255, 255);
	}
}

// ---------------------------------------------------------------------------

void ParticleEditorWindow::StopPreview(ParticleSystemManager& manager)
{
	UpdatePreviewTarget(manager, nullptr);
}

void ParticleEditorWindow::UpdatePreviewTarget(ParticleSystemManager& manager, ParticleSystemComponent* target)
{
	if (previewTarget == target)
	{
		return;
	}

	// the old target may have been destroyed; only touch it if the manager still knows it
	if (previewTarget && std::ranges::find(manager.GetSystems(), previewTarget) != manager.GetSystems().end())
	{
		previewTarget->editorPreview = false;
	}

	previewTarget = target;
}

bool ParticleEditorWindow::IsDirty(const std::string& assetName, const ParticleSystemDesc& desc)
{
	std::string text;
	ParticleAssetLibrary::ToJsonText(desc, text);

	const auto it = savedText.find(assetName);
	if (it == savedText.end())
	{
		// first time this asset is seen: whatever is loaded counts as saved
		savedText.emplace(assetName, std::move(text));
		return false;
	}

	return it->second != text;
}

void ParticleEditorWindow::MarkClean(const std::string& assetName, const ParticleSystemDesc& desc)
{
	std::string text;
	ParticleAssetLibrary::ToJsonText(desc, text);
	savedText[assetName] = std::move(text);
}

void ParticleEditorWindow::Draw(Scene& scene, ParticleSystemManager& manager, GameObject* selected,
	const bool isEditMode, const WorldToScreenFn& worldToScreen)
{
	ParticleSystemComponent* system = selected ? selected->GetComponent<ParticleSystemComponent>() : nullptr;
	UpdatePreviewTarget(manager, system);

	DrawGizmos(scene, selected, worldToScreen);

	ImGui::SetNextWindowPos({ 960.f, 10.f }, ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize({ 400.f, 740.f }, ImGuiCond_FirstUseEver);
	if (!ImGui::Begin("パーティクル"))
	{
		ImGui::End();
		return;
	}

	if (!selected)
	{
		ImGui::TextDisabled("オブジェクト未選択");
		DrawStats(manager);
		ImGui::End();
		return;
	}

	if (!system)
	{
		ImGui::TextDisabled("%s にはパーティクルシステムがありません", selected->GetName().c_str());
		ImGui::BeginDisabled(!isEditMode);
		if (ImGui::Button("パーティクルシステムを追加"))
		{
			system = &selected->AddComponent<ParticleSystemComponent>("");
			system->Stop(true);
		}
		ImGui::EndDisabled();
		if (!isEditMode)
		{
			ImGui::TextDisabled("（シーンに保存されるよう、編集モードのみ）");
		}
		DrawStats(manager);
		ImGui::End();
		return;
	}

	system->editorPreview = previewInEditMode;

	ImGui::PushItemWidth(labelWidth);
	DrawAssetBar(*system);
	DrawPlayback(*system, isEditMode);
	ImGui::Spacing();
	DrawModules(system->GetDesc());
	ImGui::PopItemWidth();

	DrawStats(manager);
	ImGui::End();
}

void ParticleEditorWindow::DrawAssetBar(ParticleSystemComponent& system)
{
	const std::string& assetName = system.GetAssetName();
	ParticleSystemDesc& desc = system.GetDesc();
	ParticleAssetLibrary& library = ParticleAssetLibrary::Instance();

	const bool dirty = IsDirty(assetName, desc);
	const std::string preview = (assetName.empty() ? std::string("（未保存）") : assetName) + (dirty ? " *" : "");

	if (ImGui::BeginCombo("アセット", preview.c_str()))
	{
		if (assetListDirty || ImGui::IsWindowAppearing())
		{
			assetNames = library.GetAssetNames();
			assetListDirty = false;
		}

		for (const std::string& name : assetNames)
		{
			if (ImGui::Selectable(name.c_str(), name == assetName))
			{
				system.SetAsset(name);
				system.Restart();
				status = "使用中：" + name;
			}
		}
		ImGui::EndCombo();
	}
	HelpTooltip("assets/particles/<名前>.json\n同じアセットを使うエミッターはすべての設定を共有します");

	if (ImGui::Button("保存"))
	{
		if (assetName.empty())
		{
			ImGui::OpenPopup("別名で保存##particle");
		}
		else if (library.Save(assetName, &status))
		{
			MarkClean(assetName, desc);
			assetListDirty = true;
		}
	}
	ImGui::SameLine();
	if (ImGui::Button("別名で保存..."))
	{
		std::snprintf(nameBuffer, sizeof(nameBuffer), "%s", assetName.c_str());
		ImGui::OpenPopup("別名で保存##particle");
	}
	ImGui::SameLine();
	if (ImGui::Button("新規..."))
	{
		nameBuffer[0] = '\0';
		ImGui::OpenPopup("新規パーティクル##particle");
	}
	ImGui::SameLine();
	ImGui::BeginDisabled(assetName.empty() || !dirty);
	if (ImGui::Button("元に戻す"))
	{
		if (library.Reload(assetName, &status))
		{
			MarkClean(assetName, desc);
			system.Restart();
		}
	}
	ImGui::EndDisabled();

	const auto namePopup = [&](const char* popupId, const bool fromCurrent)
		{
			if (!ImGui::BeginPopupModal(popupId, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
			{
				return;
			}

			ImGui::TextUnformatted("名前（半角英数字・_・-）：");
			ImGui::InputText("##name", nameBuffer, sizeof(nameBuffer), ImGuiInputTextFlags_CharsNoBlank);

			const std::string name = nameBuffer;
			const bool validName = !name.empty() &&
				std::ranges::all_of(name, [](const char c)
					{
						return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
					});
			const bool exists = validName && library.Exists(name);
			if (exists)
			{
				ImGui::TextColored({ 1.f, 0.8f, 0.3f, 1.f }, "%s は既にあります（上書きされます）", name.c_str());
			}

			ImGui::BeginDisabled(!validName);
			if (ImGui::Button("OK", { 120.f, 0.f }))
			{
				// copy first: SaveAs may replace the desc this system points at
				const ParticleSystemDesc source = fromCurrent ? desc : ParticleSystemDesc{};
				if (library.SaveAs(name, source, &status))
				{
					system.SetAsset(name);
					MarkClean(name, system.GetDesc());
					system.Restart();
					assetListDirty = true;
				}
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndDisabled();
			ImGui::SameLine();
			if (ImGui::Button("キャンセル", { 120.f, 0.f }))
			{
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		};

	namePopup("別名で保存##particle", true);
	namePopup("新規パーティクル##particle", false);

	if (!status.empty())
	{
		ImGui::TextWrapped("%s", status.c_str());
	}
}

void ParticleEditorWindow::DrawPlayback(ParticleSystemComponent& system, const bool isEditMode)
{
	ImGui::SeparatorText("再生");

	if (ImGui::Button(system.IsPlaying() && !system.IsPaused() ? "一時停止" : "再生", { 84.f, 0.f }))
	{
		if (system.IsPlaying() && !system.IsPaused())
		{
			system.Pause();
		}
		else
		{
			system.Play();
		}
	}
	ImGui::SameLine();
	if (ImGui::Button("リスタート", { 84.f, 0.f }))
	{
		system.Restart();
	}
	ImGui::SameLine();
	if (ImGui::Button("停止", { 84.f, 0.f }))
	{
		system.Stop(true);
	}
	ImGui::SameLine();
	if (ImGui::Button("10個放出"))
	{
		system.Emit(10);
	}

	if (ImGui::Checkbox("停止中もプレビュー", &previewInEditMode))
	{
		system.editorPreview = previewInEditMode;
		if (previewInEditMode && !system.IsPlaying())
		{
			system.Restart();
		}
	}
	HelpTooltip("編集モード・一時停止中もこのエミッターだけ動かす（Unity のシーンビューのプレビュー）\n"
		"一度きりのエフェクトはプレビュー中ループ再生される");

	ImGui::Text("時間 %.2f / %.2f   パーティクル %d / %d", system.GetTime(), system.GetDesc().duration,
		system.GetParticleCount(), std::min(system.GetDesc().maxParticles, ParticleSystemManager::maxParticles));
	if (isEditMode && !previewInEditMode)
	{
		ImGui::TextDisabled("編集モード中はゲームが止まっています（プレビューで確認）");
	}
}

void ParticleEditorWindow::DrawModules(ParticleSystemDesc& d)
{
	// ---------------- Main ----------------
	if (ModuleHeader("メイン", nullptr, true, "Main"))
	{
		ImGui::DragFloat("再生時間", &d.duration, 0.05f, 0.01f, 600.f, "%.2f s");
		ImGui::Checkbox("ループ", &d.looping);
		ImGui::SameLine();
		ImGui::BeginDisabled(!d.looping);
		ImGui::Checkbox("プリウォーム", &d.prewarm);
		ImGui::EndDisabled();

		MinMaxField("開始遅延", d.startDelay, 0.01f, 0.f, 60.f, "%.2f s");
		MinMaxField("生存時間", d.startLifetime, 0.01f, 0.01f, 60.f, "%.2f s");
		MinMaxField("初速", d.startSpeed, 1.f, -10000.f, 10000.f, "%.1f");
		MinMaxField("初期サイズ", d.startSize, 0.25f, 0.f, 2048.f, "%.1f");
		MinMaxField("初期回転", d.startRotation, 1.f, -720.f, 720.f, "%.0f deg");

		ImGui::ColorEdit4("初期色", &d.startColor.x, ImGuiColorEditFlags_AlphaBar);
		ImGui::Checkbox("2色の間でランダム", &d.randomStartColor);
		if (d.randomStartColor)
		{
			ImGui::ColorEdit4("初期色 2", &d.startColor2.x, ImGuiColorEditFlags_AlphaBar);
		}

		MinMaxField("重力倍率", d.gravityModifier, 0.01f, -20.f, 20.f, "%.2f");
		EnumCombo("シミュレーション空間", d.simulationSpace, simulationSpaceNames);
		HelpTooltip("ローカル：エミッターと一緒に動く\nワールド：生まれた場所に残る");
		ImGui::DragFloat("シミュレーション速度", &d.simulationSpeed, 0.01f, 0.f, 10.f, "%.2f");
		ImGui::Checkbox("起動時に再生", &d.playOnAwake);
		ImGui::SliderInt("最大パーティクル数", &d.maxParticles, 1, ParticleSystemManager::maxParticles);
		HelpTooltip("エミッターごとの上限。全エミッターの合計は 4096 まで");
		EnumCombo("停止時の動作", d.stopAction, stopActionNames);
		HelpTooltip("削除：最後のパーティクルが消えたら GameObject を削除（一度きりのエフェクト用）");

		ImGui::Checkbox("自動ランダムシード", &d.autoRandomSeed);
		if (!d.autoRandomSeed)
		{
			int seed = static_cast<int>(d.randomSeed);
			if (ImGui::DragInt("ランダムシード", &seed, 1.f, 0, INT32_MAX))
			{
				d.randomSeed = static_cast<uint32_t>(std::max(seed, 0));
			}
		}
	}

	// ---------------- Emission ----------------
	if (ModuleHeader("放出", &d.emissionEnabled, true, "Emission"))
	{
		ImGui::BeginDisabled(!d.emissionEnabled);
		MinMaxField("時間あたりの放出数", d.rateOverTime, 0.5f, 0.f, 10000.f, "%.1f /s");
		MinMaxField("距離あたりの放出数", d.rateOverDistance, 0.01f, 0.f, 100.f, "%.2f /unit");

		ImGui::TextUnformatted("バースト");
		if (ImGui::BeginTable("bursts", 6, ImGuiTableFlags_Borders | ImGuiTableFlags_SizingStretchProp))
		{
			ImGui::TableSetupColumn("時間");
			ImGui::TableSetupColumn("個数");
			ImGui::TableSetupColumn("回数");
			ImGui::TableSetupColumn("間隔");
			ImGui::TableSetupColumn("確率");
			ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 20.f);
			ImGui::TableHeadersRow();

			int removeIndex = -1;
			for (int i = 0; i < static_cast<int>(d.bursts.size()); i++)
			{
				ParticleBurst& burst = d.bursts[i];
				ImGui::PushID(i);
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				ImGui::SetNextItemWidth(-FLT_MIN);
				ImGui::DragFloat("##time", &burst.time, 0.01f, 0.f, 600.f, "%.2f");
				ImGui::TableNextColumn();
				ImGui::SetNextItemWidth(-FLT_MIN);
				float count = burst.count.min;
				if (ImGui::DragFloat("##count", &count, 0.5f, 0.f, 4096.f, "%.0f"))
				{
					burst.count = MinMaxFloat(count);
				}
				ImGui::TableNextColumn();
				ImGui::SetNextItemWidth(-FLT_MIN);
				ImGui::DragInt("##cycles", &burst.cycles, 0.1f, 0, 1000);
				HelpTooltip("0 = 無限");
				ImGui::TableNextColumn();
				ImGui::SetNextItemWidth(-FLT_MIN);
				ImGui::DragFloat("##interval", &burst.interval, 0.01f, 0.01f, 60.f, "%.2f");
				ImGui::TableNextColumn();
				ImGui::SetNextItemWidth(-FLT_MIN);
				ImGui::SliderFloat("##probability", &burst.probability, 0.f, 1.f, "%.2f");
				ImGui::TableNextColumn();
				if (ImGui::SmallButton("x"))
				{
					removeIndex = i;
				}
				ImGui::PopID();
			}
			ImGui::EndTable();

			if (removeIndex >= 0)
			{
				d.bursts.erase(d.bursts.begin() + removeIndex);
			}
		}
		if (ImGui::SmallButton("+ バースト追加"))
		{
			d.bursts.push_back({});
		}
		ImGui::EndDisabled();
	}

	// ---------------- Shape ----------------
	if (ModuleHeader("形状", &d.shapeEnabled, false, "Shape"))
	{
		ImGui::BeginDisabled(!d.shapeEnabled);
		EnumCombo("形状", d.shapeType, shapeTypeNames);

		switch (d.shapeType)
		{
		case ParticleShapeType::Point:
			ImGui::SliderFloat("円弧", &d.arc, 0.f, 360.f, "%.0f deg");
			break;
		case ParticleShapeType::Circle:
			ImGui::DragFloat("半径", &d.shapeRadius, 0.5f, 0.f, 4096.f, "%.1f");
			ImGui::SliderFloat("半径の厚み", &d.radiusThickness, 0.f, 1.f, "%.2f");
			HelpTooltip("0：縁からだけ放出、1：円全体から放出");
			ImGui::SliderFloat("円弧", &d.arc, 0.f, 360.f, "%.0f deg");
			break;
		case ParticleShapeType::Cone:
			ImGui::SliderFloat("角度", &d.coneAngle, 0.f, 180.f, "%.0f deg");
			ImGui::DragFloat("半径", &d.shapeRadius, 0.5f, 0.f, 4096.f, "%.1f");
			ImGui::SliderFloat("半径の厚み", &d.radiusThickness, 0.f, 1.f, "%.2f");
			break;
		case ParticleShapeType::Box:
			ImGui::DragFloat2("ボックスサイズ", &d.boxSize.x, 0.5f, 0.f, 8192.f, "%.1f");
			break;
		case ParticleShapeType::Edge:
			ImGui::DragFloat("半径", &d.shapeRadius, 0.5f, 0.f, 4096.f, "%.1f");
			HelpTooltip("線の長さの半分");
			break;
		}

		ImGui::DragFloat2("位置", &d.shapeOffset.x, 0.5f, -4096.f, 4096.f, "%.1f");
		ImGui::DragFloat("回転", &d.shapeRotation, 1.f, -360.f, 360.f, "%.0f deg");
		ImGui::SliderFloat("方向のランダム化", &d.randomizeDirection, 0.f, 1.f, "%.2f");
		ImGui::EndDisabled();
	}

	// ---------------- Velocity over Lifetime ----------------
	if (ModuleHeader("生存期間の速度", &d.velocityEnabled, false, "Velocity over Lifetime"))
	{
		ImGui::BeginDisabled(!d.velocityEnabled);
		MinMaxField("X", d.velocityX, 0.5f, -10000.f, 10000.f, "%.1f");
		MinMaxField("Y", d.velocityY, 0.5f, -10000.f, 10000.f, "%.1f");
		ImGui::TextDisabled("ワールド軸。パーティクル自身の速度に加算されます");
		ImGui::EndDisabled();
	}

	// ---------------- Limit Velocity over Lifetime ----------------
	if (ModuleHeader("速度の制限", &d.limitVelocityEnabled, false, "Limit Velocity over Lifetime"))
	{
		ImGui::BeginDisabled(!d.limitVelocityEnabled);
		ImGui::DragFloat("速度の上限", &d.speedLimit, 1.f, 0.f, 100000.f, "%.0f");
		ImGui::SliderFloat("超過分の減衰", &d.limitDampen, 0.f, 1.f, "%.2f");
		ImGui::DragFloat("空気抵抗", &d.drag, 0.01f, 0.f, 100.f, "%.2f");
		ImGui::EndDisabled();
	}

	// ---------------- Inherit Velocity ----------------
	if (ModuleHeader("速度の継承", &d.inheritVelocityEnabled, false, "Inherit Velocity"))
	{
		ImGui::BeginDisabled(!d.inheritVelocityEnabled);
		ImGui::DragFloat("倍率", &d.inheritVelocity, 0.01f, -10.f, 10.f, "%.2f");
		ImGui::EndDisabled();
	}

	// ---------------- Color over Lifetime ----------------
	if (ModuleHeader("生存期間の色", &d.colorOverLifetimeEnabled, false, "Color over Lifetime"))
	{
		ImGui::BeginDisabled(!d.colorOverLifetimeEnabled);
		GradientEditor("colorGradient", d.colorOverLifetime);
		ImGui::EndDisabled();
	}

	// ---------------- Size over Lifetime ----------------
	if (ModuleHeader("生存期間のサイズ", &d.sizeOverLifetimeEnabled, false, "Size over Lifetime"))
	{
		ImGui::BeginDisabled(!d.sizeOverLifetimeEnabled);
		CurveEditor("sizeCurve", d.sizeOverLifetime, 0.f, 1.f);
		ImGui::EndDisabled();
	}

	// ---------------- Rotation over Lifetime ----------------
	if (ModuleHeader("生存期間の回転", &d.rotationOverLifetimeEnabled, false, "Rotation over Lifetime"))
	{
		ImGui::BeginDisabled(!d.rotationOverLifetimeEnabled);
		MinMaxField("角速度", d.angularVelocity, 1.f, -3600.f, 3600.f, "%.0f deg/s");
		ImGui::EndDisabled();
	}

	// ---------------- Erosion over Lifetime ----------------
	if (ModuleHeader("生存期間の侵食", &d.erosionEnabled, false, "Erosion"))
	{
		ImGui::BeginDisabled(!d.erosionEnabled);
		CurveEditor("erosionCurve", d.erosionOverLifetime, 0.f, 1.f);
		ImGui::SliderFloat("境界のぼかし", &d.erosionEdge, 0.001f, 1.f, "%.3f");
		ImGui::DragFloat("ノイズの細かさ", &d.erosionNoiseScale, 0.05f, 0.1f, 32.f, "%.2f");
		ImGui::TextDisabled("0 = そのまま、1 = 完全に侵食");
		ImGui::EndDisabled();
	}

	// ---------------- Collision ----------------
	if (ModuleHeader("衝突", &d.collisionEnabled, false, "Collision"))
	{
		ImGui::BeginDisabled(!d.collisionEnabled);
		EnumCombo("モード##collision", d.collisionMode, collisionModeNames);
		ImGui::DragFloat("半径スケール", &d.radiusScale, 0.01f, 0.f, 4.f, "%.2f");
		HelpTooltip("衝突半径 = サイズ × 0.5 × この値\n"
			"小さくすると面にめり込み、めり込んだ部分は接触面フェードで消える");

		if (d.collisionMode == ParticleCollisionMode::Bounce)
		{
			MinMaxField("反発係数", d.bounce, 0.01f, 0.f, 2.f, "%.2f");
			MinMaxField("接線方向の減衰", d.dampen, 0.01f, 0.f, 1.f, "%.2f");
			ImGui::SliderFloat("衝突ごとの寿命減少", &d.lifetimeLoss, 0.f, 1.f, "%.2f");
			ImGui::DragFloat("消滅する最低速度", &d.minKillSpeed, 0.5f, 0.f, 10000.f, "%.1f");
		}
		else if (d.collisionMode == ParticleCollisionMode::Spread)
		{
			ImGui::DragFloat("広がる量", &d.spreadAmount, 0.01f, 0.f, 20.f, "%.2f");
			HelpTooltip("面に沿って伸びる量。1 = 2倍の長さ");
			ImGui::DragFloat("広がる時間", &d.spreadTime, 0.01f, 0.001f, 10.f, "%.2f s");
			ImGui::DragFloat("滑りの摩擦", &d.spreadFriction, 0.05f, 0.f, 100.f, "%.2f");
			ImGui::DragFloat("接触後の寿命", &d.contactLifetime, 0.01f, 0.001f, 30.f, "%.2f s");
			ImGui::DragFloat("接触面フェード幅", &d.contactFadeWidth, 0.1f, 0.f, 256.f, "%.1f");
			HelpTooltip("接触した面（当たった軸が X でも Y でも）より内側の部分をフェードさせる\n0 = オフ");
		}

		ImGui::Checkbox("トリガーとも衝突", &d.collideWithTriggers);
		ImGui::TextUnformatted("衝突するタグ");
		constexpr int tagCount = static_cast<int>(sizeof(objectTagNames) / sizeof(objectTagNames[0]));
		for (int i = 0; i < tagCount; i++)
		{
			bool on = (d.collidesWith >> i) & 1u;
			if (i % 2 == 1)
			{
				ImGui::SameLine(ImGui::GetContentRegionAvail().x * 0.5f);
			}
			if (ImGui::Checkbox(objectTagNames[i], &on))
			{
				d.collidesWith = on ? (d.collidesWith | (1u << i)) : (d.collidesWith & ~(1u << i));
			}
		}
		ImGui::EndDisabled();
	}

	// ---------------- Texture Sheet Animation ----------------
	if (ModuleHeader("テクスチャシート", &d.textureSheetEnabled, false, "Texture Sheet Animation"))
	{
		ImGui::BeginDisabled(!d.textureSheetEnabled);
		int tiles[2] = { d.tilesX, d.tilesY };
		if (ImGui::DragInt2("タイル数（X, Y）", tiles, 0.1f, 1, 64))
		{
			d.tilesX = std::clamp(tiles[0], 1, 64);
			d.tilesY = std::clamp(tiles[1], 1, 64);
		}
		EnumCombo("モード##sheet", d.sheetMode, sheetModeNames);
		if (d.sheetMode == ParticleSheetMode::OverLifetime)
		{
			ImGui::DragFloat("サイクル数", &d.sheetCycles, 0.05f, 0.f, 100.f, "%.2f");
		}
		ImGui::EndDisabled();
	}

	// ---------------- Renderer ----------------
	if (ModuleHeader("レンダラー", nullptr, true, "Renderer"))
	{
		if (textureBufferSource != d.texturePath)
		{
			std::snprintf(texturePathBuffer, sizeof(texturePathBuffer), "%s", d.texturePath.c_str());
			textureBufferSource = d.texturePath;
		}
		if (ImGui::InputTextWithHint("テクスチャ", "空 = 白", texturePathBuffer, sizeof(texturePathBuffer)))
		{
			d.texturePath = texturePathBuffer;
			textureBufferSource = d.texturePath;
		}
		HelpTooltip("他のアセットと同じ相対パス（例：../../assets/particles/smoke.png）\n"
			"通常の（乗算済みでない）アルファで OK。乗算はシェーダーで行う");

		EnumCombo("形状##render", d.renderShape, renderShapeNames);
		ImGui::SliderFloat("端のフェード", &d.edgeFade, 0.f, 1.f, "%.2f");
		HelpTooltip("0：くっきり\n0より大きい：端に向かってフェード。四角では四隅が先に 0 になる");

		EnumCombo("描画モード", d.renderMode, renderModeNames);
		if (d.renderMode == ParticleRenderMode::Stretched)
		{
			ImGui::DragFloat("長さスケール", &d.lengthScale, 0.01f, 0.f, 20.f, "%.2f");
			ImGui::DragFloat("速度スケール", &d.speedScale, 0.001f, 0.f, 1.f, "%.3f");
		}

		ImGui::SliderFloat("加算度", &d.additive, 0.f, 1.f, "%.2f");
		HelpTooltip("乗算済みアルファ合成：0 = 通常のアルファ合成（ほこり）、1 = 加算（火花・光）");

		int layerIndex = 1;
		for (int i = 0; i < static_cast<int>(std::size(layerOptions)); i++)
		{
			if (layerOptions[i].layer == d.renderLayer)
			{
				layerIndex = i;
			}
		}
		if (ImGui::BeginCombo("ソートレイヤー", layerOptions[layerIndex].name))
		{
			for (int i = 0; i < static_cast<int>(std::size(layerOptions)); i++)
			{
				if (ImGui::Selectable(layerOptions[i].name, i == layerIndex))
				{
					d.renderLayer = layerOptions[i].layer;
				}
			}
			ImGui::EndCombo();
		}
		ImGui::DragInt("レイヤー内の順序", &d.sortOrder, 0.1f, -1000, 1000);
	}
}

void ParticleEditorWindow::DrawStats(const ParticleSystemManager& manager)
{
	const ParticleSystemManager::Stats& s = manager.GetStats();

	ImGui::Spacing();
	if (!ImGui::CollapsingHeader("統計（全エミッター）"))
	{
		return;
	}

	ImGui::Text("生存数：%d / %d", s.alive, ParticleSystemManager::maxParticles);
	ImGui::Text("エミッター：%d（更新 %d、カリング %d）", s.systems, s.simulatedSystems, s.culledSystems);
	ImGui::Text("描画：%d 個 / ドローコール %d 回", s.drawn, s.drawCalls);
	ImGui::Text("コライダーの写し：%d 個、セル %d", s.collision.shapes, s.collision.cells);
	ImGui::Text("スイープ %d  判定 %d  ヒット %d", s.collision.sweeps, s.collision.shapeTests, s.collision.hits);
	ImGui::Text("更新 %.3f  写し作成 %.3f ms", s.simulateMs, s.collisionBuildMs);
	ImGui::Text("衝突 %.3f  描画準備 %.3f ms", s.collideMs, s.renderBuildMs);
}

void ParticleEditorWindow::DrawGizmos(Scene& scene, GameObject* selected, const WorldToScreenFn& worldToScreen)
{
	ImDrawList* draw = ImGui::GetForegroundDrawList();

	// every emitter gets a small marker, since an emitter has no sprite to click on
	for (const auto& object : scene.GetObjects())
	{
		if (!object->GetComponent<ParticleSystemComponent>())
		{
			continue;
		}

		const DirectX::XMFLOAT3 pos = object->GetTransform()->GetPosition();
		const ImVec2 p = worldToScreen({ pos.x, pos.y });
		const bool isSelected = object.get() == selected;
		const ImU32 color = isSelected ? IM_COL32(255, 200, 0, 255) : IM_COL32(120, 220, 255, 200);
		draw->AddQuad({ p.x, p.y - 7.f }, { p.x + 7.f, p.y }, { p.x, p.y + 7.f }, { p.x - 7.f, p.y }, color, 2.f);
	}

	if (!selected)
	{
		return;
	}

	const ParticleSystemComponent* system = selected->GetComponent<ParticleSystemComponent>();
	if (!system || !system->GetDesc().shapeEnabled)
	{
		return;
	}

	// emission shape of the selected emitter
	const ParticleSystemDesc& d = system->GetDesc();
	const TransformComponent* transform = selected->GetTransform();
	const DirectX::XMFLOAT3 pos = transform->GetPosition();
	const float rotation = transform->GetRotation().z + d.shapeRotation * degToRad;
	const float emitterRot = transform->GetRotation().z;

	const auto toScreen = [&](DirectX::XMFLOAT2 local)
		{
			// shape space -> emitter space (shape rotation + offset) -> world
			const float c = std::cos(rotation);
			const float s = std::sin(rotation);
			const float ec = std::cos(emitterRot);
			const float es = std::sin(emitterRot);
			const DirectX::XMFLOAT2 offset = { d.shapeOffset.x * ec - d.shapeOffset.y * es, d.shapeOffset.x * es + d.shapeOffset.y * ec };
			return worldToScreen({
				pos.x + offset.x + local.x * c - local.y * s,
				pos.y + offset.y + local.x * s + local.y * c
				});
		};

	const ImU32 color = GizmoColor();
	const float coneLength = 48.f;

	switch (d.shapeType)
	{
	case ParticleShapeType::Point:
	case ParticleShapeType::Circle:
		{
			const float radius = d.shapeType == ParticleShapeType::Point ? 12.f : std::max(d.shapeRadius, 1.f);
			const int segments = 32;
			for (int i = 0; i < segments; i++)
			{
				const float a0 = d.arc * degToRad * static_cast<float>(i) / segments;
				const float a1 = d.arc * degToRad * static_cast<float>(i + 1) / segments;
				draw->AddLine(toScreen({ std::cos(a0) * radius, std::sin(a0) * radius }),
					toScreen({ std::cos(a1) * radius, std::sin(a1) * radius }), color, 1.5f);
			}
			break;
		}
	case ParticleShapeType::Cone:
		{
			const float r = d.shapeRadius;
			const float a = d.coneAngle * degToRad;
			const DirectX::XMFLOAT2 left = { -r, 0.f };
			const DirectX::XMFLOAT2 right = { r, 0.f };
			draw->AddLine(toScreen(left), toScreen(right), color, 1.5f);
			draw->AddLine(toScreen(left), toScreen({ -r - std::sin(a) * coneLength, std::cos(a) * coneLength }), color, 1.5f);
			draw->AddLine(toScreen(right), toScreen({ r + std::sin(a) * coneLength, std::cos(a) * coneLength }), color, 1.5f);
			break;
		}
	case ParticleShapeType::Box:
		{
			const float hx = d.boxSize.x * 0.5f;
			const float hy = d.boxSize.y * 0.5f;
			draw->AddQuad(toScreen({ -hx, -hy }), toScreen({ hx, -hy }), toScreen({ hx, hy }), toScreen({ -hx, hy }), color, 1.5f);
			draw->AddLine(toScreen({ 0.f, 0.f }), toScreen({ 0.f, coneLength }), color, 1.f);
			break;
		}
	case ParticleShapeType::Edge:
		draw->AddLine(toScreen({ -d.shapeRadius, 0.f }), toScreen({ d.shapeRadius, 0.f }), color, 1.5f);
		draw->AddLine(toScreen({ 0.f, 0.f }), toScreen({ 0.f, coneLength }), color, 1.f);
		break;
	}
}
