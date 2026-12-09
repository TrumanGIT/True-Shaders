#pragma once

#include "Features/PointLightOcclusion/PointLightOcclusion.h"

#include <array>
#include <cstdint>
#include <vector>

struct ID3D11Buffer;
struct ID3D11Texture2D;
struct ID3D11DepthStencilView;
struct ID3D11RenderTargetView;
struct ID3D11ShaderResourceView;
struct ID3D11VertexShader;
struct ID3D11PixelShader;
struct ID3D11DepthStencilState;
struct ID3D11RasterizerState;
struct ID3D11InputLayout;

class CubeDepthMap
{
public:
	void Update(const PointLightOcclusion::Collection& a_collection);
	void Render();
	void DrawPreview();
	void SetContrast(float a_contrast);
	ID3D11ShaderResourceView* GetCubeSRV() const { return cubeSRV.get(); }
	const RE::NiLight* GetCubeLight() const { return lastLight; }
	bool IsCubeReady() const { return cubeReady; }

private:
	struct Shape
	{
		winrt::com_ptr<ID3D11Buffer> vertexBuffer;
		winrt::com_ptr<ID3D11Buffer> indexBuffer;
		std::uint32_t indexCount = 0;
	};

	bool EnsureResources();
	void RebuildGeometry(const PointLightOcclusion::Collection& a_collection);
	void RenderCube();
	void RenderPreviews();
	void Release();

	std::vector<Shape> shapes;
	std::vector<const RE::BSTriShape*> lastShapePointers;
	const RE::NiLight* lastLight = nullptr;
	float lastRadius = 0.f;
	std::uint32_t lastPassId = 0;
	float contrast = 1.0f;
	bool cubeDirty = false;
	bool cubeReady = false;
	bool previewDirty = true;
	bool initialized = false;

	winrt::com_ptr<ID3D11InputLayout> inputLayout;
	winrt::com_ptr<ID3D11Texture2D> cubeTexture;
	std::array<winrt::com_ptr<ID3D11DepthStencilView>, 6> faceDSVs;
	winrt::com_ptr<ID3D11ShaderResourceView> cubeSRV;
	winrt::com_ptr<ID3D11DepthStencilState> depthState;
	winrt::com_ptr<ID3D11RasterizerState> rasterState;
	winrt::com_ptr<ID3D11Buffer> faceCB;
	winrt::com_ptr<ID3D11VertexShader> vertexShader;
	winrt::com_ptr<ID3D11PixelShader> depthPixelShader;
	winrt::com_ptr<ID3D11PixelShader> previewPixelShader;

	std::array<winrt::com_ptr<ID3D11Texture2D>, 6> previewTextures;
	std::array<winrt::com_ptr<ID3D11Texture2D>, 6> previewDepthTextures;
	std::array<winrt::com_ptr<ID3D11RenderTargetView>, 6> previewRTVs;
	std::array<winrt::com_ptr<ID3D11DepthStencilView>, 6> previewDSVs;
	std::array<winrt::com_ptr<ID3D11ShaderResourceView>, 6> previewSRVs;
};