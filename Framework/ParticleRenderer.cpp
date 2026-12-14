#include "ParticleRenderer.h"

#include <algorithm>
#include <cstddef>
#include <cstring>

#include "InputLayout.h"
#include "PixelShader.h"
#include "Renderer.h"
#include "VertexShader.h"

namespace
{
	struct ParticleTransforms
	{
		DirectX::XMMATRIX view;
		DirectX::XMMATRIX projection;
	};
}

ParticleRenderer::ParticleRenderer(Renderer& renderer)
{
	ID3D11Device* device = renderer.GetDevice().Get();

	vertexShader = std::make_unique<VertexShader>(renderer, L"ParticleVertexShader.cso");
	pixelShader = std::make_unique<PixelShader>(renderer, L"ParticlePixelShader.cso");

	// slot 0: the quad corner, slot 1: one ParticleInstance per particle
	std::vector<D3D11_INPUT_ELEMENT_DESC> layout =
	{
		{ "CORNER", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
		{ "IPOSAXIS", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(ParticleInstance, posAxisX), D3D11_INPUT_PER_INSTANCE_DATA, 1 },
		{ "IAXISY", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(ParticleInstance, axisYSeed), D3D11_INPUT_PER_INSTANCE_DATA, 1 },
		{ "ICOLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(ParticleInstance, color), D3D11_INPUT_PER_INSTANCE_DATA, 1 },
		{ "IUVRECT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(ParticleInstance, uvRect), D3D11_INPUT_PER_INSTANCE_DATA, 1 },
		{ "IPARAMS", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(ParticleInstance, params), D3D11_INPUT_PER_INSTANCE_DATA, 1 },
		{ "ICLIP", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(ParticleInstance, clipPlane), D3D11_INPUT_PER_INSTANCE_DATA, 1 },
		{ "IEXTRA", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, offsetof(ParticleInstance, extra), D3D11_INPUT_PER_INSTANCE_DATA, 1 },
	};
	inputLayout = std::make_unique<InputLayout>(renderer, layout, vertexShader->GetByteCode());

	// unit quad, corners at +-0.5 like the sprite quad
	const DirectX::XMFLOAT2 corners[4] = { { -0.5f, -0.5f }, { -0.5f, 0.5f }, { 0.5f, 0.5f }, { 0.5f, -0.5f } };
	D3D11_BUFFER_DESC vbd = {};
	vbd.Usage = D3D11_USAGE_IMMUTABLE;
	vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
	vbd.ByteWidth = sizeof(corners);
	D3D11_SUBRESOURCE_DATA vsd = {};
	vsd.pSysMem = corners;
	device->CreateBuffer(&vbd, &vsd, &quadVertexBuffer);

	// clockwise, same winding as the sprite quad (culling is the default back-face)
	const uint16_t indices[6] = { 0, 1, 2, 0, 2, 3 };
	D3D11_BUFFER_DESC ibd = {};
	ibd.Usage = D3D11_USAGE_IMMUTABLE;
	ibd.BindFlags = D3D11_BIND_INDEX_BUFFER;
	ibd.ByteWidth = sizeof(indices);
	D3D11_SUBRESOURCE_DATA isd = {};
	isd.pSysMem = indices;
	device->CreateBuffer(&ibd, &isd, &quadIndexBuffer);

	// fixed size: the pool can never hold more than maxInstances, so it never reallocates
	D3D11_BUFFER_DESC instd = {};
	instd.Usage = D3D11_USAGE_DYNAMIC;
	instd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
	instd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	instd.ByteWidth = sizeof(ParticleInstance) * maxInstances;
	device->CreateBuffer(&instd, nullptr, &instanceBuffer);

	D3D11_BUFFER_DESC cbd = {};
	cbd.Usage = D3D11_USAGE_DYNAMIC;
	cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	cbd.ByteWidth = sizeof(ParticleTransforms);
	device->CreateBuffer(&cbd, nullptr, &transformCBuffer);

	// premultiplied alpha: src is already multiplied by its alpha in the shader
	D3D11_BLEND_DESC bd = {};
	bd.RenderTarget[0].BlendEnable = TRUE;
	bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
	bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
	bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
	bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
	bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
	bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
	bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
	device->CreateBlendState(&bd, &premultipliedBlend);

	// linear: particles are scaled a lot, point sampling would shimmer
	D3D11_SAMPLER_DESC sd = {};
	sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
	sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
	sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	device->CreateSamplerState(&sd, &sampler);
}

ParticleRenderer::~ParticleRenderer() = default;

void ParticleRenderer::Upload(Renderer& renderer, const std::vector<ParticleInstance>& instances)
{
	uploadedCount = static_cast<UINT>(std::min<size_t>(instances.size(), maxInstances));
	if (uploadedCount == 0)
	{
		return;
	}

	ID3D11DeviceContext* ctx = renderer.GetContext().Get();
	D3D11_MAPPED_SUBRESOURCE msr;
	if (SUCCEEDED(ctx->Map(instanceBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &msr)))
	{
		std::memcpy(msr.pData, instances.data(), sizeof(ParticleInstance) * uploadedCount);
		ctx->Unmap(instanceBuffer.Get(), 0);
	}
}

void ParticleRenderer::Begin(Renderer& renderer)
{
	ID3D11DeviceContext* ctx = renderer.GetContext().Get();

	{
		ParticleTransforms t;
		t.view = DirectX::XMMatrixTranspose(renderer.GetView());
		t.projection = DirectX::XMMatrixTranspose(renderer.GetProj());

		D3D11_MAPPED_SUBRESOURCE msr;
		if (SUCCEEDED(ctx->Map(transformCBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &msr)))
		{
			std::memcpy(msr.pData, &t, sizeof(t));
			ctx->Unmap(transformCBuffer.Get(), 0);
		}
	}

	vertexShader->Bind(renderer);
	pixelShader->Bind(renderer);
	inputLayout->Bind(renderer);

	// b0 is rebound by every sprite's TransformCBuffer, so taking it here is safe.
	// PS b3 (sprite flip, bound once by Renderer) is left untouched.
	ctx->VSSetConstantBuffers(0, 1, transformCBuffer.GetAddressOf());
	ctx->PSSetSamplers(0, 1, sampler.GetAddressOf());

	ID3D11Buffer* buffers[2] = { quadVertexBuffer.Get(), instanceBuffer.Get() };
	const UINT strides[2] = { sizeof(DirectX::XMFLOAT2), sizeof(ParticleInstance) };
	const UINT offsets[2] = { 0, 0 };
	ctx->IASetVertexBuffers(0, 2, buffers, strides, offsets);
	ctx->IASetIndexBuffer(quadIndexBuffer.Get(), DXGI_FORMAT_R16_UINT, 0);
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

	ctx->OMSetBlendState(premultipliedBlend.Get(), nullptr, 0xFFFFFFFF);
}

void ParticleRenderer::Draw(Renderer& renderer, ID3D11ShaderResourceView* texture, const UINT firstInstance,
	const UINT instanceCount)
{
	if (instanceCount == 0 || firstInstance + instanceCount > uploadedCount)
	{
		return;
	}

	ID3D11DeviceContext* ctx = renderer.GetContext().Get();
	ctx->PSSetShaderResources(0, 1, &texture);
	ctx->DrawIndexedInstanced(6, instanceCount, 0, 0, firstInstance);
}

void ParticleRenderer::End(Renderer& renderer)
{
	ID3D11DeviceContext* ctx = renderer.GetContext().Get();

	// sprites only set their own vertex buffer in slot 0; unbind slot 1 so nothing
	// later reads stale instance data by accident
	ID3D11Buffer* nullBuffer = nullptr;
	const UINT zero = 0;
	ctx->IASetVertexBuffers(1, 1, &nullBuffer, &zero, &zero);

	// back to the normal 2D blend state that sprites expect
	renderer.SetAlphaEnabled(true);
}
