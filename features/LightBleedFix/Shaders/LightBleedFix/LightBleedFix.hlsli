#ifndef LIGHT_BLEED_FIX_HLSLI
#define LIGHT_BLEED_FIX_HLSLI

namespace LightBleedFix
{
	static const uint LightFlag = (1u << 16);

	struct OccluderLight
	{
		float3 PositionWS;  // absolute world position (NOT camera-relative)
		float Radius;       // radius the cube was built with
		uint Slot;          // cube index in the cube array
		uint Enabled;       // 0 = unused entry
		float2 Pad;
	};

	// t32/t33 are free in Community Shaders 1.8.4 and Open Shaders; they must
	// match CubeDepthMap.h kLbfFirstSlot (32).
	TextureCubeArray<float> CubeDepth : register(t32);
	StructuredBuffer<OccluderLight> Lights : register(t33);

	// Must equal CubeDepthMap.h kCubeMaxLights.
	static const uint MaxLights = 32;
	static const float Bias = 0.01;        // in dist/radius units
	// Must match the constants in Manager.h: kSwingCap (48) + kMaxSwingLimit (72) + 16 margin = 136 units.
	static const float MatchDistSq = 136.0 * 136.0;  // 136 units

	static const float2 PcfTaps[8] = {
		float2(-0.326212, -0.405805), float2(-0.840144, -0.073580),
		float2(-0.695914,  0.457137), float2(-0.203345,  0.620716),
		float2( 0.962340, -0.194983), float2( 0.473434, -0.480026),
		float2( 0.519456,  0.767022), float2( 0.185461, -0.893124)
	};

	// The cube slot comes from LightLimitFix::LightData::lbfSlot (LightLimitFix.h),
	// written by the Light Bleed Fix plugin into Overlay.h lbfSlot (CS pad1C).
	// The slot is slot + 1; 0 means no cube. No position search, no DebugMode scan.
	// lightPos and pixelPos are camera-relative; cameraPosAdjust converts them to world space.
	float GetVisibility(uint encodedSlot, float3 lightPos, float3 pixelPos, float3 cameraPosAdjust, SamplerState samp)
	{
		// The plugin writes the debug view into every entry, including disabled ones.
		const uint dbg = (uint)Lights[0].Pad.y;

		if (encodedSlot == 0 || encodedSlot > MaxLights)
			return (dbg == 1) ? 0.0 : 1.0;  // no cube for this light yet: vanilla (debug 1 still shows unmatched)

		OccluderLight o = Lights[encodedSlot - 1];
		if (o.Enabled == 0)
			return (dbg == 1) ? 0.0 : 1.0;  // slot released or not built yet

		float3 lightWS = lightPos + cameraPosAdjust;
		float3 dm = lightWS - o.PositionWS;
		if (dot(dm, dm) > MatchDistSq)
			return 1.0;  // guard: stale slot during a one-frame handover

		// The cube was drawn around the light at its build position (o.PositionWS),
		// so the live light position must no longer be used as the cube origin.
		float3 pixelWS = pixelPos + cameraPosAdjust;
		float3 toPixel = pixelWS - o.PositionWS;
		float dist = length(toPixel) / o.Radius;
		float softness = o.Pad.x;
		float stored = 0.0f;

		if (dbg == 4 || dbg == 5 || softness <= 0.001) {
			stored = CubeDepth.SampleLevel(samp, float4(toPixel, (float)o.Slot), 0);
			if (dbg == 4) return saturate(stored);
			if (dbg == 5) return saturate(dist);
		}
		if (dbg == 2)
			return 0.0;
		if (dbg == 3)
			return (dist <= 1.0) ? 1.0 : 0.0;

		if (softness <= 0.001) {
			return (dist - Bias <= stored) ? 1.0 : 0.0;
		}

		float3 dir = normalize(toPixel);
		float3 up = abs(dir.z) < 0.99 ? float3(0, 0, 1) : float3(1, 0, 0);
		float3 right = normalize(cross(up, dir));
		up = cross(dir, right);

		float bias = Bias + 0.5 * softness / o.Radius;  // offset taps tilt the depth compare; avoid acne
		float lit = 0.0;
		[unroll] for (uint t = 0; t < 8; t++) {
			float3 d = toPixel + (right * PcfTaps[t].x + up * PcfTaps[t].y) * softness;
			float stored = CubeDepth.SampleLevel(samp, float4(d, (float)o.Slot), 0);
			lit += (dist - bias <= stored) ? 1.0 : 0.0;
		}
		return lit * 0.125;
	}
}

#endif