cbuffer FaceConstants : register(b0)
{
	float4x4 ViewProj;
	float Radius;
	float Contrast;
	float2 Pad;
};

struct VertexInput
{
	float3 Position : POSITION;
};

struct VertexOutput
{
	float4 Position : SV_Position;
	float3 Relative : TEXCOORD0;
};

VertexOutput VSMain(VertexInput input)
{
	VertexOutput output;
	output.Position = mul(ViewProj, float4(input.Position, 1.0f));
	output.Relative = input.Position;
	return output;
}

float DepthFor(VertexOutput input)
{
	return saturate(length(input.Relative) / max(Radius, 1e-6f));
}

struct DepthOutput
{
	float4 Color : SV_Target0;
	float Depth : SV_Depth;
};

DepthOutput DepthPSMain(VertexOutput input)
{
	DepthOutput output;
	output.Color = 0.0f;
	output.Depth = DepthFor(input);
	return output;
}

float4 PreviewPSMain(VertexOutput input) : SV_Target0
{
	float depth = DepthFor(input);
	depth = saturate((depth - 0.5f) * Contrast + 0.5f);
	return float4(depth, depth, depth, 1.0f);
}