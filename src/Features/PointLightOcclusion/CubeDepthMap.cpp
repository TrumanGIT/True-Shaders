#include "Features/PointLightOcclusion/CubeDepthMap.h"

#include "Globals.h"
#include "Utils/D3D.h"

#include <DirectXMath.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>

namespace
{
	struct FaceConstants
	{
		DirectX::SimpleMath::Matrix ViewProj;
		float Radius;
		float Contrast;
		float Pad[2];
	};
	static_assert(sizeof(FaceConstants) == 80, "FaceConstants must be 80 bytes");

	struct Face
	{
		const char* Name;
		DirectX::SimpleMath::Vector3 Forward;
		DirectX::SimpleMath::Vector3 Right;
		DirectX::SimpleMath::Vector3 Up;
	};

	const Face kFaces[6] = {
		{ "+X", { 1, 0, 0 }, { 0, 0, -1 }, { 0, 1, 0 } },
		{ "-X", { -1, 0, 0 }, { 0, 0, 1 }, { 0, 1, 0 } },
		{ "+Y", { 0, 1, 0 }, { 1, 0, 0 }, { 0, 0, -1 } },
		{ "-Y", { 0, -1, 0 }, { 1, 0, 0 }, { 0, 0, 1 } },
		{ "+Z", { 0, 0, 1 }, { 1, 0, 0 }, { 0, 1, 0 } },
		{ "-Z", { 0, 0, -1 }, { -1, 0, 0 }, { 0, 1, 0 } },
	};

	constexpr float kFaceSize = 256.0f;

	DirectX::SimpleMath::Matrix BuildFaceViewProj(int a_face, float a_radius)
	{
		const Face& face = kFaces[a_face];

		DirectX::SimpleMath::Matrix view = DirectX::SimpleMath::Matrix::Identity;
		view._11 = face.Right.x; view._12 = face.Right.y; view._13 = face.Right.z;
		view._21 = face.Up.x;    view._22 = face.Up.y;    view._23 = face.Up.z;
		view._31 = face.Forward.x; view._32 = face.Forward.y; view._33 = face.Forward.z;

		const float far = a_radius * 10.0f + 10.0f;
		auto projection = DirectX::SimpleMath::Matrix::CreatePerspectiveFieldOfViewLH(
			DirectX::XMConvertToRadians(90.0f), 1.0f, 0.01f, far);

		return projection * view;
	}

	class ScopedState
	{
	public:
		explicit ScopedState(ID3D11DeviceContext* a_context)
			: context(a_context)
		{
			context->OMGetRenderTargets(8, rtvs.data(), &dsv);
			context->OMGetDepthStencilState(&depthStencilState, &stencilRef);
			context->RSGetState(&rasterState);
			UINT viewportCount = 16;
			context->RSGetViewports(&viewportCount, viewports.data());
			savedViewportCount = viewportCount;
			context->IAGetInputLayout(&inputLayout);
			context->VSGetShader(&vertexShader, nullptr, 0);
			context->PSGetShader(&pixelShader, nullptr, 0);
			context->VSGetConstantBuffers(16, vsConstantBuffers, vsConstantBufferCounts);
			context->PSGetConstantBuffers(16, psConstantBuffers, psConstantBufferCounts);

			UINT vertexBufferCount = 1;
			context->IAGetVertexBuffers(0, 1, &vertexBuffer, &vertexStride, &vertexOffset);
			context->IAGetIndexBuffer(&indexBuffer, &indexFormat, &indexOffset);
			topology = context->IAGetPrimitiveTopology();
		}

		~ScopedState()
		{
			context->VSSetConstantBuffers(16, vsConstantBuffers, vsConstantBufferCounts);
			context->PSSetConstantBuffers(16, psConstantBuffers, psConstantBufferCounts);
			context->VSSetShader(vertexShader, nullptr, 0);
			context->PSSetShader(pixelShader, nullptr, 0);
			context->IASetInputLayout(inputLayout);
			{
				ID3D11Buffer* vertexBuffer = this->vertexBuffer;
				UINT stride = this->vertexStride;
				UINT offset = this->vertexOffset;
				context->IASetVertexBuffers(0, 1, &vertexBuffer, stride, &offset);
				context->IASetIndexBuffer(indexBuffer, indexFormat, indexOffset);
			}
			context->IASetPrimitiveTopology(topology);
			context->RSSetViewports(savedViewportCount, viewports);
			context->RSSetState(rasterState);
			context->OMSetDepthStencilState(depthStencilState, stencilRef);
			{
				ID3D11RenderTargetView* renderTargets[8];
				std::memcpy(renderTargets, rtvs.data(), sizeof(renderTargets));
				context->OMSetRenderTargets(8, renderTargets, dsv);
			}
			Release();
		}

		void BindConstantBuffer(ID3D11Buffer* a_buffer)
		{
			context->VSSetConstantBuffers(0, 1, &a_buffer);
			context->PSSetConstantBuffers(0, 1, &a_buffer);
		}

	private:
		void Release()
		{
			for (ID3D11RenderTargetView* renderTarget : rtvs) {
				if (renderTarget)
					renderTarget->Release();
			}
			if (dsv)
				dsv->Release();
			if (depthStencilState)
				depthStencilState->Release();
			if (rasterState)
				rasterState->Release();
			if (inputLayout)
				inputLayout->Release();
			if (vertexShader)
				vertexShader->Release();
			if (pixelShader)
				pixelShader->Release();
			for (ID3D11Buffer* buffer : vsConstantBuffers) {
				if (buffer)
					buffer->Release();
			}
			for (ID3D11Buffer* buffer : psConstantBuffers) {
				if (buffer)
					buffer->Release();
			}
			if (vertexBuffer)
				vertexBuffer->Release();
			if (indexBuffer)
				indexBuffer->Release();
		}

		ID3D11DeviceContext* context = nullptr;
		std::array<ID3D11RenderTargetView*, 8> rtvs{};
		ID3D11DepthStencilView* dsv = nullptr;
		ID3D11DepthStencilState* depthStencilState = nullptr;
		UINT stencilRef = 0;
		ID3D11RasterizerState* rasterState = nullptr;
		D3D11_VIEWPORT viewports[16]{};
		UINT savedViewportCount = 0;
		ID3D11InputLayout* inputLayout = nullptr;
		ID3D11VertexShader* vertexShader = nullptr;
		ID3D11PixelShader* pixelShader = nullptr;
		ID3D11Buffer* vsConstantBuffers[16]{};
		UINT vsConstantBufferCounts[16]{};
		ID3D11Buffer* psConstantBuffers[16]{};
		UINT psConstantBufferCounts[16]{};
		ID3D11Buffer* vertexBuffer = nullptr;
		UINT vertexStride = 0;
		UINT vertexOffset = 0;
		ID3D11Buffer* indexBuffer = nullptr;
		DXGI_FORMAT indexFormat = DXGI_FORMAT_UNKNOWN;
		UINT indexOffset = 0;
		D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
	};
}

void CubeDepthMap::SetContrast(float a_contrast)
{
	contrast = a_contrast;
}

void CubeDepthMap::Update(const PointLightOcclusion::Collection& a_collection)
{
	if (!EnsureResources())
		return;

	if (a_collection.shapes.empty()) {
		shapes.clear();
		lastShapePointers.clear();
		lastLight = nullptr;
		lastRadius = 0.f;
		lastPassId = 0;
		return;
	}

	bool same = !lastShapePointers.empty() && a_collection.shapes.size() == lastShapePointers.size();
	if (same) {
		for (size_t i = 0; i < a_collection.shapes.size(); ++i) {
			if (a_collection.shapes[i].get() != lastShapePointers[i]) {
				same = false;
				break;
			}
		}
		same = same && a_collection.light == lastLight && a_collection.radius == lastRadius && a_collection.passId == lastPassId;
	}

	if (same)
		return;

	RebuildGeometry(a_collection);

	lastShapePointers.clear();
	for (const auto& shape : a_collection.shapes)
		lastShapePointers.push_back(shape.get());
	lastLight = a_collection.light;
	lastRadius = a_collection.radius;
	lastPassId = a_collection.passId;
}

void CubeDepthMap::RebuildGeometry(const PointLightOcclusion::Collection& a_collection)
{
	shapes.clear();
	if (!globals::d3d::device)
		return;

	const RE::NiPoint3 lightPosition = a_collection.light ? a_collection.light->world.translate : RE::NiPoint3();

	for (size_t i = 0; i < a_collection.shapes.size(); ++i) {
		const auto* triShape = a_collection.shapes[i].get();
		if (!triShape)
			continue;
		if (i == 7 && triShape->name == "ApoParWall01")
			continue; // leave ApoParWall01:7 skipped

		auto& runtime = triShape->GetGeometryRuntimeData();
		auto& vertexDesc = runtime.vertexDesc;
		if (!(vertexDesc.GetFlags() & RE::BSGraphics::Vertex::VF_VERTEX))
			continue;

		const uint32_t stride = vertexDesc.GetSize();
		const uint32_t positionOffset = vertexDesc.GetAttributeOffset(RE::BSGraphics::Vertex::VA_POSITION);
		const auto triShapeData = triShape->GetTrishapeRuntimeData();
		const uint32_t vertexCount = triShapeData.vertexCount;
		const uint32_t triangleCount = triShapeData.triangleCount;

		if (!runtime.rawVertexData || !runtime.rawIndexData || vertexCount == 0 || triangleCount == 0)
			continue;

		const auto* positionBase = static_cast<const std::byte*>(runtime.rawVertexData) + positionOffset;
		std::vector<DirectX::SimpleMath::Vector3> positions;
		positions.reserve(vertexCount);
		for (uint32_t vertex = 0; vertex < vertexCount; ++vertex) {
			const float* position = reinterpret_cast<const float*>(positionBase + vertex * stride);
			const RE::NiPoint3 local(position[0], position[1], position[2]);
			RE::NiPoint3 world = triShape->world * local;
			world -= lightPosition;
			positions.emplace_back(world.x, world.y, world.z);
		}

		const uint32_t indexCount = triangleCount * 3;
		const auto* indices = static_cast<const uint16_t*>(runtime.rawIndexData);

		if (stride != 32)
			logger::warn("[CubeDepthMap] unexpected vertex stride {} (expected 32)", stride);
		logger::info("[CubeDepthMap] shape {} verts {} stride {} posOffset {} indices {} (16-bit)", i, vertexCount, stride, positionOffset, indexCount);

		Shape shape;
		D3D11_BUFFER_DESC vertexDescDesc{};
		vertexDescDesc.Usage = D3D11_USAGE_DEFAULT;
		vertexDescDesc.ByteWidth = sizeof(DirectX::SimpleMath::Vector3) * positions.size();
		vertexDescDesc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
		vertexDescDesc.CPUAccessFlags = 0;
		D3D11_SUBRESOURCE_DATA vertexData{};
		vertexData.pData = positions.data();
		vertexData.SysMemPitch = vertexDescDesc.ByteWidth;
		vertexData.SysMemSlicePitch = 0;
		if (FAILED(globals::d3d::device->CreateBuffer(&vertexDescDesc, &vertexData, shape.vertexBuffer.put())))
			continue;

		D3D11_BUFFER_DESC indexBufferDesc{};
		indexBufferDesc.Usage = D3D11_USAGE_DEFAULT;
		uint32_t indexBytes = sizeof(uint16_t) * indexCount;
		indexBytes = (indexBytes + 3u) & ~3u;
		indexBufferDesc.ByteWidth = indexBytes;
		indexBufferDesc.BindFlags = D3D11_BIND_INDEX_BUFFER;
		indexBufferDesc.CPUAccessFlags = 0;
		D3D11_SUBRESOURCE_DATA indexData{};
		indexData.pData = const_cast<uint16_t*>(indices);
		indexData.SysMemPitch = 0;
		indexData.SysMemSlicePitch = 0;
		if (FAILED(globals::d3d::device->CreateBuffer(&indexBufferDesc, &indexData, shape.indexBuffer.put())))
			continue;

		shape.indexCount = indexCount;
		shapes.push_back(std::move(shape));
	}
}

bool CubeDepthMap::EnsureResources()
{
	if (initialized)
		return true;

	auto* device = globals::d3d::device;
	if (!device)
		return false;

	vertexShader = reinterpret_cast<ID3D11VertexShader*>(Util::CompileShader(
		L"Data\\Shaders\\LightLimitFix\\CubeDepthMap.hlsl", {}, "vs_5_0", "VSMain"));
	depthPixelShader = reinterpret_cast<ID3D11PixelShader*>(Util::CompileShader(
		L"Data\\Shaders\\LightLimitFix\\CubeDepthMap.hlsl", {}, "ps_5_0", "DepthPSMain"));
	previewPixelShader = reinterpret_cast<ID3D11PixelShader*>(Util::CompileShader(
		L"Data\\Shaders\\LightLimitFix\\CubeDepthMap.hlsl", {}, "ps_5_0", "PreviewPSMain"));

	if (!vertexShader || !depthPixelShader || !previewPixelShader) {
		logger::error("[CubeDepthMap] shader compilation failed");
		Release();
		return false;
	}

	winrt::com_ptr<ID3DBlob> shaderBlob;
	if (FAILED(vertexShader->GetBufferByIndex(0, shaderBlob.put()))) {
		logger::error("[CubeDepthMap] could not get vertex shader bytecode");
		Release();
		return false;
	}

	D3D11_INPUT_ELEMENT_DESC inputElement{};
	inputElement.SemanticName = "POSITION";
	inputElement.SemanticIndex = 0;
	inputElement.Format = DXGI_FORMAT_R32G32B32_FLOAT;
	inputElement.InputSlot = 0;
	inputElement.AlignedByteOffset = 0;
	inputElement.InputSlotClass = D3D11_INPUT_PER_VERTEX_DATA;
	inputElement.InstanceStepRate = 0;
	if (FAILED(device->CreateInputLayout(&inputElement, 1, shaderBlob->GetBufferPointer(), shaderBlob->GetBufferSize(), inputLayout.put()))) {
		logger::error("[CubeDepthMap] could not create input layout");
		Release();
		return false;
	}

	D3D11_DEPTH_STENCIL_DESC depthDesc{};
	depthDesc.DepthEnable = TRUE;
	depthDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
	depthDesc.DepthFunc = D3D11_COMPARISON_LESS;
	depthDesc.StencilEnable = FALSE;
	if (FAILED(device->CreateDepthStencilState(&depthDesc, depthState.put()))) {
		logger::error("[CubeDepthMap] could not create depth state");
		Release();
		return false;
	}

	D3D11_RASTERIZER_DESC rasterDesc{};
	rasterDesc.FillMode = D3D11_FILL_SOLID;
	rasterDesc.CullMode = D3D11_CULL_NONE;
	rasterDesc.FrontCounterClockwise = FALSE;
	rasterDesc.DepthBias = 0;
	rasterDesc.SlopeScaledDepthBias = 0.0f;
	rasterDesc.DepthBiasClamp = 0.0f;
	rasterDesc.DepthClipEnable = TRUE;
	rasterDesc.ScissorEnable = FALSE;
	if (FAILED(device->CreateRasterizerState(&rasterDesc, rasterState.put()))) {
		logger::error("[CubeDepthMap] could not create rasterizer state");
		Release();
		return false;
	}

	D3D11_BUFFER_DESC constantBufferDesc{};
	constantBufferDesc.Usage = D3D11_USAGE_DYNAMIC;
	constantBufferDesc.ByteWidth = sizeof(FaceConstants);
	constantBufferDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	constantBufferDesc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	if (FAILED(device->CreateBuffer(&constantBufferDesc, nullptr, faceCB.put()))) {
		logger::error("[CubeDepthMap] could not create constant buffer");
		Release();
		return false;
	}

	D3D11_TEXTURE2D_DESC cubeDesc{};
	cubeDesc.Width = static_cast<UINT>(kFaceSize);
	cubeDesc.Height = static_cast<UINT>(kFaceSize);
	cubeDesc.MipLevels = 1;
	cubeDesc.ArraySize = 6;
	cubeDesc.Format = DXGI_FORMAT_R32_TYPELESS;
	cubeDesc.SampleDesc.Count = 1;
	cubeDesc.Usage = D3D11_USAGE_DEFAULT;
	cubeDesc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
	cubeDesc.MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE;
	if (FAILED(device->CreateTexture2D(&cubeDesc, nullptr, cubeTexture.put()))) {
		logger::error("[CubeDepthMap] could not create cube texture");
		Release();
		return false;
	}

	for (int face = 0; face < 6; ++face) {
		D3D11_DEPTH_STENCIL_VIEW_DESC viewDesc{};
		viewDesc.Format = DXGI_FORMAT_D32_FLOAT;
		viewDesc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D_ARRAY;
		viewDesc.Texture2DArray.FirstArraySlice = face;
		viewDesc.Texture2DArray.ArraySize = 1;
		viewDesc.DepthStencilAspect = D3D11_DSVA_ALL_FEATURES;
		if (FAILED(device->CreateDepthStencilView(cubeTexture.get(), &viewDesc, faceDSVs[face].put()))) {
			logger::error("[CubeDepthMap] could not create face depth view {}", face);
			Release();
			return false;
		}
	}

	D3D11_SHADER_RESOURCE_VIEW_DESC cubeSRVDesc{};
	cubeSRVDesc.Format = DXGI_FORMAT_R32_FLOAT;
	cubeSRVDesc.ViewDimension = D3D11_SRV_DIMENSION_CUBEMAP;
	cubeSRVDesc.CubeResource.MostDetailedMip = 0;
	cubeSRVDesc.CubeResource.MipLevels = 1;
	cubeSRVDesc.CubeResource.WholeArrayMode = TRUE;
	if (FAILED(device->CreateShaderResourceView(cubeTexture.get(), &cubeSRVDesc, cubeSRV.put()))) {
		logger::error("[CubeDepthMap] could not create cube SRV");
		Release();
		return false;
	}

	for (int face = 0; face < 6; ++face) {
		D3D11_TEXTURE2D_DESC textureDesc{};
		textureDesc.Width = static_cast<UINT>(kFaceSize);
		textureDesc.Height = static_cast<UINT>(kFaceSize);
		textureDesc.MipLevels = 1;
		textureDesc.ArraySize = 1;
		textureDesc.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS;
		textureDesc.SampleDesc.Count = 1;
		textureDesc.Usage = D3D11_USAGE_DEFAULT;
		textureDesc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
		if (FAILED(device->CreateTexture2D(&textureDesc, nullptr, previewTextures[face].put()))) {
			logger::error("[CubeDepthMap] could not create preview texture");
			Release();
			return false;
		}

		D3D11_RENDER_TARGET_VIEW_DESC renderTargetDesc{};
		renderTargetDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		renderTargetDesc.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
		renderTargetDesc.Texture2D.MipSlice = 0;
		if (FAILED(device->CreateRenderTargetView(previewTextures[face].get(), &renderTargetDesc, previewRTVs[face].put()))) {
			logger::error("[CubeDepthMap] could not create preview RTV");
			Release();
			return false;
		}

		D3D11_TEXTURE2D_DESC depthTextureDesc{};
		depthTextureDesc.Width = static_cast<UINT>(kFaceSize);
		depthTextureDesc.Height = static_cast<UINT>(kFaceSize);
		depthTextureDesc.MipLevels = 1;
		depthTextureDesc.ArraySize = 1;
		depthTextureDesc.Format = DXGI_FORMAT_D32_FLOAT;
		depthTextureDesc.SampleDesc.Count = 1;
		depthTextureDesc.Usage = D3D11_USAGE_DEFAULT;
		depthTextureDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
		if (FAILED(device->CreateTexture2D(&depthTextureDesc, nullptr, previewDepthTextures[face].put()))) {
			logger::error("[CubeDepthMap] could not create preview depth texture");
			Release();
			return false;
		}

		D3D11_DEPTH_STENCIL_VIEW_DESC depthViewDesc{};
		depthViewDesc.Format = DXGI_FORMAT_D32_FLOAT;
		depthViewDesc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
		depthViewDesc.Texture2D.MipSlice = 0;
		depthViewDesc.DepthStencilAspect = D3D11_DSVA_ALL_FEATURES;
		if (FAILED(device->CreateDepthStencilView(previewDepthTextures[face].get(), &depthViewDesc, previewDSVs[face].put()))) {
			logger::error("[CubeDepthMap] could not create preview DSV");
			Release();
			return false;
		}

		D3D11_SHADER_RESOURCE_VIEW_DESC shaderResourceDesc{};
		shaderResourceDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		shaderResourceDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
		shaderResourceDesc.Texture2D.MostDetailedMip = 0;
		shaderResourceDesc.Texture2D.MipLevels = 1;
		if (FAILED(device->CreateShaderResourceView(previewTextures[face].get(), &shaderResourceDesc, previewSRVs[face].put()))) {
			logger::error("[CubeDepthMap] could not create preview SRV");
			Release();
			return false;
		}
	}

	initialized = true;
	return true;
}

void CubeDepthMap::Render()
{
	if (!initialized || shapes.empty())
		return;

	RenderCube();
	RenderPreviews();
}

void CubeDepthMap::RenderCube()
{
	auto* context = globals::d3d::context;
	if (!context || !faceCB || !depthState || !rasterState || !inputLayout)
		return;

	ScopedState state(context);

	D3D11_VIEWPORT viewport{};
	viewport.Width = kFaceSize;
	viewport.Height = kFaceSize;
	viewport.MinDepth = 0.0f;
	viewport.MaxDepth = 1.0f;

	for (int face = 0; face < 6; ++face) {
		FaceConstants constants{};
		constants.ViewProj = BuildFaceViewProj(face, lastRadius);
		constants.Radius = lastRadius;
		constants.Contrast = 1.0f;

		D3D11_MAPPED_SUBRESOURCE mapped{};
		if (SUCCEEDED(context->Map(faceCB.get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
			std::memcpy(mapped.pData, &constants, sizeof(constants));
			context->Unmap(faceCB.get(), 0);
		}

		ID3D11RenderTargetView* nullRenderTarget = nullptr;
		context->OMSetRenderTargets(0, &nullRenderTarget, faceDSVs[face].get());
		context->ClearDepthStencilView(faceDSVs[face].get(), D3D11_CLEAR_DEPTH, 1.0f, 0);

		context->RSSetViewports(1, &viewport);
		context->OMSetDepthStencilState(depthState.get(), 0);
		context->RSSetState(rasterState.get());
		context->IASetInputLayout(inputLayout.get());
		context->VSSetShader(vertexShader.get(), nullptr, 0);
		context->PSSetShader(depthPixelShader.get(), nullptr, 0);
		state.BindConstantBuffer(faceCB.get());
		context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

		for (const auto& shape : shapes) {
			ID3D11Buffer* vertexBuffer = shape.vertexBuffer.get();
			ID3D11Buffer* indexBuffer = shape.indexBuffer.get();
			UINT stride = sizeof(DirectX::SimpleMath::Vector3);
			UINT offset = 0;
			context->IASetVertexBuffers(0, 1, &vertexBuffer, stride, &offset);
			context->IASetIndexBuffer(indexBuffer, DXGI_FORMAT_R16_UINT, 0);
			context->DrawIndexed(shape.indexCount, 0, 0);
		}
	}
}

void CubeDepthMap::RenderPreviews()
{
	auto* context = globals::d3d::context;
	if (!context || !faceCB || !previewPixelShader || !inputLayout || !previewRTVs[0])
		return;

	ScopedState state(context);

	const float clearColor[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	D3D11_VIEWPORT viewport{};
	viewport.Width = kFaceSize;
	viewport.Height = kFaceSize;
	viewport.MinDepth = 0.0f;
	viewport.MaxDepth = 1.0f;

	for (int face = 0; face < 6; ++face) {
		FaceConstants constants{};
		constants.ViewProj = BuildFaceViewProj(face, lastRadius);
		constants.Radius = lastRadius;
		constants.Contrast = contrast;

		D3D11_MAPPED_SUBRESOURCE mapped{};
		if (SUCCEEDED(context->Map(faceCB.get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
			std::memcpy(mapped.pData, &constants, sizeof(constants));
			context->Unmap(faceCB.get(), 0);
		}

		context->OMSetRenderTargets(1, previewRTVs[face].getAddressOf(), previewDSVs[face].get());
		context->ClearRenderTargetView(previewRTVs[face].get(), clearColor);
		context->ClearDepthStencilView(previewDSVs[face].get(), D3D11_CLEAR_DEPTH, 1.0f, 0);

		context->RSSetViewports(1, &viewport);
		context->OMSetDepthStencilState(depthState.get(), 0);
		context->RSSetState(rasterState.get());
		context->IASetInputLayout(inputLayout.get());
		context->VSSetShader(vertexShader.get(), nullptr, 0);
		context->PSSetShader(previewPixelShader.get(), nullptr, 0);
		state.BindConstantBuffer(faceCB.get());
		context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

		for (const auto& shape : shapes) {
			ID3D11Buffer* vertexBuffer = shape.vertexBuffer.get();
			ID3D11Buffer* indexBuffer = shape.indexBuffer.get();
			UINT stride = sizeof(DirectX::SimpleMath::Vector3);
			UINT offset = 0;
			context->IASetVertexBuffers(0, 1, &vertexBuffer, stride, &offset);
			context->IASetIndexBuffer(indexBuffer, DXGI_FORMAT_R16_UINT, 0);
			context->DrawIndexed(shape.indexCount, 0, 0);
		}
	}
}

void CubeDepthMap::DrawPreview()
{
	if (!initialized || !previewSRVs[0])
		return;

	ImGui::Text("Point Light Occlusion Cube Depth");
	for (int face = 0; face < 6; ++face) {
		ImGui::Text("%s", kFaces[face].Name);
		ImGui::SameLine();
		ImGui::Image(previewSRVs[face].get(), ImVec2(128.0f, 128.0f));
		if (face < 5)
			ImGui::SameLine();
	}
}

void CubeDepthMap::Release()
{
	shapes.clear();
	lastShapePointers.clear();

	inputLayout.Reset();
	cubeTexture.Reset();
	for (auto& view : faceDSVs)
		view.Reset();
	cubeSRV.Reset();
	depthState.Reset();
	rasterState.Reset();
	faceCB.Reset();
	vertexShader.Reset();
	depthPixelShader.Reset();
	previewPixelShader.Reset();
	for (auto& texture : previewTextures)
		texture.Reset();
	for (auto& texture : previewDepthTextures)
		texture.Reset();
	for (auto& renderTarget : previewRTVs)
		renderTarget.Reset();
	for (auto& view : previewDSVs)
		view.Reset();
	for (auto& shaderResource : previewSRVs)
		shaderResource.Reset();

	initialized = false;
}