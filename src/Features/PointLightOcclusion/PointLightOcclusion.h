#pragma once

#include "RE/N/NiLight.h"
#include "RE/N/NiSmartPointer.h"
#include "RE/B/BSTriShape.h"
#include "RE/B/BSCoreTypes.h"

#include <cstdint>
#include <eastl/unordered_map.h>
#include <eastl/unordered_set.h>
#include <eastl/vector.h>

/**
 * @brief Collects occluder shapes for flagged point lights.
 *
 * Debug/collection only. Disabled by default. Collected shapes are held with
 * their target (NiPointer) so they stay valid until the target is released.
 */
class PointLightOcclusion
{
public:
	void BeginFrame(bool a_enabled);
	void SetEnabled(bool a_enabled);
	void Collect(const RE::NiLight* a_light, RE::FormID a_formID, float a_radius);
	void EndFrame();
	void Reset();

	struct Collection
	{
		const RE::NiLight* light = nullptr;
		float radius = 0.f;
		std::uint32_t passId = 0;
		eastl::vector<RE::NiPointer<RE::BSTriShape>> shapes;
	};

	bool GetCollection(Collection& a_out) const;

private:
	struct Target
	{
		RE::FormID formID = 0;
		float radius = 0.f;
		bool collected = false;
		eastl::vector<RE::NiPointer<RE::BSTriShape>> shapes;
	};

	void CollectTarget(const RE::NiLight* a_light, RE::FormID a_formID, float a_radius, eastl::vector<RE::NiPointer<RE::BSTriShape>>& a_shapes);

	bool enabled = false;
	std::uint32_t passId = 0;
	eastl::unordered_map<const RE::NiLight*, Target> targets;
	eastl::unordered_set<const RE::NiLight*> currentLights;
};