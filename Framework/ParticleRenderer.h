#pragma once
#include "Win.h" // NOMINMAX before any <windows.h>
#include <d3d11.h>
#include <DirectXMath.h>
#include <memory>
#include <vector>
#include <wrl/client.h>

class InputLayout;
class PixelShader;
class VertexShader;
class Renderer;

// Per-particle data streamed to the GPU each frame (instance buffer, slot 1).
// The quad's corners are fixed (slot 0); the vertex shader places each corner with
// pos + corner.x * axisX + corner.y * axisY, so size, rotation, velocity stretch and
// the "spread" squash on contact are all just a 2x2 basis built on the CPU.
struct ParticleInstance
{
	DirectX::XMFLOAT4 posAxisX; // xy: world position, zw: world-space X axis (already scaled by size)
	DirectX::XMFLOAT4 axisYSeed; // xy: world-space Y axis, z: random seed 0..1, w: erosion noise scale
	DirectX::XMFLOAT4 color; // straight (non-premultiplied) RGBA, the shader premultiplies
	DirectX::XMFLOAT4 uvRect; // xy: uv offset, zw: uv scale (texture sheet frame)
	DirectX::XMFLOAT4 params; // x: erosion 0..1, y: erosion edge, z: edge fade, w: additive 0..1
	DirectX::XMFLOAT4 clipPlane; // xy: surface normal, z: plane distance, w: fade width (0 = off)
	DirectX::XMFLOAT4 extra; // x: shape (0 quad, 1 circle)
};

// Draws particles with one premultiplied-alpha blend state:
//   rgb = color.rgb * a, alpha = a * (1 - additive)
// additive = 0 is normal alpha blending, additive = 1 is pure additive,
// so dust and sparks never need a blend state change between them.
class ParticleRenderer
{
public:
	static constexpr UINT maxInstances = 4096;

	explicit ParticleRenderer(Renderer& renderer);
	~ParticleRenderer();

	ParticleRenderer(const ParticleRenderer&) = delete;
	ParticleRenderer& operator=(const ParticleRenderer&) = delete;

	// one Map/Discard per frame for every particle on screen
	void Upload(Renderer& renderer, const std::vector<ParticleInstance>& instances);

	// Begin binds the pipeline; Draw only swaps the texture; End restores the sprite blend state
	void Begin(Renderer& renderer);
	void Draw(Renderer& renderer, ID3D11ShaderResourceView* texture, UINT firstInstance, UINT instanceCount);
	void End(Renderer& renderer);

private:
	std::unique_ptr<VertexShader> vertexShader;
	std::unique_ptr<PixelShader> pixelShader;
	std::unique_ptr<InputLayout> inputLayout;

	Microsoft::WRL::ComPtr<ID3D11Buffer> quadVertexBuffer;
	Microsoft::WRL::ComPtr<ID3D11Buffer> quadIndexBuffer;
	Microsoft::WRL::ComPtr<ID3D11Buffer> instanceBuffer;
	Microsoft::WRL::ComPtr<ID3D11Buffer> transformCBuffer;
	Microsoft::WRL::ComPtr<ID3D11BlendState> premultipliedBlend;
	Microsoft::WRL::ComPtr<ID3D11SamplerState> sampler;

	UINT uploadedCount = 0;
};
