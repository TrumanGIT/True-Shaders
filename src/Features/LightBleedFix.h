#pragma once

#include <bit>
#include <cstdint>

#include "Feature.h"
#include "Features/InverseSquareLighting/Common.h"

/**
 * @brief Core feature enabling Lighting shader support for Light Bleed Fix.
 *
 * Light Bleed Fix (an SKSE plugin) keeps point lights from shining through walls: it renders a
 * depth cubemap for each light it handles and binds the cubemaps, with a table of those lights,
 * to the Lighting pixel shader at t32 and t33. The LIGHT_BLEED_FIX define in Lighting.hlsl
 * multiplies each Light Limit Fix point light's shadow by the plugin's visibility for it.
 *
 * Self-disables in PostPostLoad when the plugin is absent, so the Lighting shaders keep their exact
 * form and nothing reads the two slots. That runs before shader cache validation, so installing or
 * removing the plugin recompiles the Lighting shaders through regular feature validation.
 */
struct LightBleedFix : Feature
{
	// Contract with the Light Bleed Fix plugin (must match its include/Overlay.h):
	//  - overlay flags (RuntimeLightDataExt::flags) bit 16 = gate
	//  - overlay lbfSlot (RuntimeLightDataExt::lbfSlot; CS pad1C) = cube slot + 1, 0 = none; only meaningful while bit 16 is set
	static constexpr uint32_t kGateBit = 1u << 16;
	static constexpr uint32_t kMaxSlots = 32;  // must equal LightBleedFix.hlsli MaxLights and the plugin's kCubeMaxLights

	/** @brief The plugin's slot + 1 for a flagged light; 0 when unflagged, unset or out of range. */
	static uint32_t ReadSlot(RE::NiLight* a_light) noexcept
	{
		const auto* overlay = ISLCommon::RuntimeLightDataExt::Get(a_light);
		if (!(overlay->flags.underlying() & kGateBit))
			return 0u;
		const uint32_t enc = std::bit_cast<uint32_t>(overlay->lbfSlot);
		return enc <= kMaxSlots ? enc : 0u;
	}

	virtual inline std::string GetName() override { return "Light Bleed Fix"; }
	virtual inline std::string GetShortName() override { return "LightBleedFix"; }
	virtual inline std::string_view GetShaderDefineName() override { return "LIGHT_BLEED_FIX"; }
	virtual inline bool HasShaderDefine(RE::BSShader::Type t) override { return t == RE::BSShader::Type::Lighting; }
	virtual std::string_view GetCategory() const override { return FeatureCategories::kLighting; }

	virtual std::pair<std::string, std::vector<std::string>> GetFeatureSummary() override
	{
		return { "Stops point lights from shining through walls, in support of the Light Bleed Fix SKSE plugin.",
			{ "Active only while the Light Bleed Fix SKSE plugin is installed.",
				"Without the plugin, Lighting shaders are unchanged." } };
	}

	virtual void DrawSettings() override;

	/** @brief Disables the feature when the Light Bleed Fix plugin is not installed. */
	virtual void PostPostLoad() override;

	virtual bool IsCore() const override { return true; }
};
