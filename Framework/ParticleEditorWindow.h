#pragma once
#include <DirectXMath.h>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include <imgui.h>

class GameObject;
class ParticleSystemComponent;
class ParticleSystemManager;
class Scene;
struct ParticleSystemDesc;

// "Particle System" editor window, laid out like Unity's ParticleSystem inspector
// (Main / Emission / Shape / ... / Renderer, each module with an enable checkbox).
// It edits the shared asset of the selected object's ParticleSystemComponent and
// saves it to assets/particles/<asset>.json.
class ParticleEditorWindow
{
public:
	using WorldToScreenFn = std::function<ImVec2(DirectX::XMFLOAT2)>;

	// call every frame while the editor is visible
	void Draw(Scene& scene, ParticleSystemManager& manager, GameObject* selected, bool isEditMode,
		const WorldToScreenFn& worldToScreen);

	// call when the editor is hidden so no emitter keeps previewing
	void StopPreview(ParticleSystemManager& manager);

private:
	void DrawAssetBar(ParticleSystemComponent& system);
	void DrawPlayback(ParticleSystemComponent& system, bool isEditMode);
	void DrawModules(ParticleSystemDesc& desc);
	void DrawStats(const ParticleSystemManager& manager);
	void DrawGizmos(Scene& scene, GameObject* selected, const WorldToScreenFn& worldToScreen);

	void UpdatePreviewTarget(ParticleSystemManager& manager, ParticleSystemComponent* target);
	bool IsDirty(const std::string& assetName, const ParticleSystemDesc& desc);
	void MarkClean(const std::string& assetName, const ParticleSystemDesc& desc);

private:
	ParticleSystemComponent* previewTarget = nullptr;
	bool previewInEditMode = true;

	std::string status;
	std::vector<std::string> assetNames;
	bool assetListDirty = true;

	char nameBuffer[64] = {};
	char texturePathBuffer[260] = {};
	std::string textureBufferSource; // which asset/path the buffer was filled from

	// json text of each asset as it was last loaded / saved, for the "*" mark
	std::unordered_map<std::string, std::string> savedText;
};
