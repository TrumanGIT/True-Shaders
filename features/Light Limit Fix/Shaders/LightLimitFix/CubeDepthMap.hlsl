cbuffer FaceConstants : register(b0)
{
	row_major float4x4 ViewProj;  // C++ uploads rows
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

float DepthPSMain(VertexOutput input) : SV_Depth
{
	return DepthFor(input);
}

float4 PreviewPSMain(VertexOutput input) : SV_Target0
{
	float depth = DepthFor(input);
	depth = saturate((depth - 0.5f) * Contrast + 0.5f);
	return float4(depth, depth, depth, 1.0f);
}