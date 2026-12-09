#include "PointLightOcclusion.h"

#include "Effects11.h"
#include "RE/B/BSGeometry.h"
#include "RE/B/BSTriShape.h"
#include "RE/B/BSVisit.h"
#include "RE/N/NiAlphaProperty.h"
#include "RE/N/NiAVObject.h"
#include "RE/N/NiBound.h"
#include "RE/N/NiPoint3.h"
#include "RE/T/TES.h"
#include "RE/T/TESForm.h"
#include "RE/T/TESObjectLIGH.h"
#include "RE/T/TESObjectREFR.h"
#include "RE/T/TESObjectSTAT.h"

namespace
{
	bool Touches(const RE::NiPoint3& a_pos, float a_radius, const RE::NiBound& a_bound)
	{
		return a_pos.GetDistance(a_bound.center) <= a_radius + a_bound.radius;
	}
}

void PointLightOcclusion::BeginFrame(bool a_enabled)
{
	if (a_enabled == enabled)
		return;

	enabled = a_enabled;
	Reset();
	logger::info("[PO] {} pass {:u}", a_enabled ? "enabled (re-collecting)" : "disabled (releasing shapes)", passId);
}

void PointLightOcclusion::SetEnabled(bool a_enabled)
{
	BeginFrame(a_enabled);
}

void PointLightOcclusion::Reset()
{
	++passId;
	targets.clear();
	currentLights.clear();
}

void PointLightOcclusion::Collect(const RE::NiLight* a_light, RE::FormID a_formID, float a_radius)
{
	if (!enabled || !a_light || a_radius <= 0.f)
		return;

	currentLights.insert(a_light);

	auto it = targets.try_emplace(a_light).first;
	auto& target = it->second;
	if (target.formID != a_formID) {
		target.formID = a_formID;
		target.shapes.clear();
		target.collected = false;
	}
	if (target.collected)
		return;

	target.shapes.clear();
	CollectTarget(a_light, a_formID, a_radius, target.shapes);
	target.collected = true;
}

void PointLightOcclusion::EndFrame()
{
	if (!enabled)
		return;

	for (auto it = targets.begin(); it != targets.end();) {
		if (currentLights.find(it->first) != currentLights.end())
			++it;
		else
			it = targets.erase(it);
	}
	currentLights.clear();
}

void PointLightOcclusion::CollectTarget(const RE::NiLight* a_light, RE::FormID a_formID, float a_radius, eastl::vector<RE::NiPointer<RE::BSTriShape>>& a_shapes)
{
	const auto pos = a_light->world.translate;
	const auto touches = [&pos, a_radius](const RE::NiBound& a_bound) {
		return Touches(pos, a_radius, a_bound);
	};

	std::uint32_t statics = 0, staticsOutside = 0;
	std::uint32_t meshes = 0, collected = 0, skipped = 0;

	auto* lighForm = RE::TESForm::LookupByID(a_formID);
	auto* ligh = lighForm ? lighForm->As<RE::TESObjectLIGH>() : nullptr;
	const auto rawFlags = ligh ? ligh->data.flags.underlying() : 0u;

	logger::info("[PO pass {:u}] TARGET begin light={:p} form=0x{:08X} pos=({:f},{:f},{:f}) radius={:f} rawFlags=0x{:08X} ({:u}) bit18={:u}",
		passId, reinterpret_cast<const void*>(a_light), a_formID, pos.x, pos.y, pos.z, a_radius,
		rawFlags, rawFlags, (rawFlags >> 18) & 1u);

	auto* tes = RE::TES::GetSingleton();
	if (!tes) {
		logger::info("[PO pass {:u}] TARGET end light={:p} form=0x{:08X} statics={:u} staticsOutside={:u} meshes={:u} collected={:u} skipped={:u} shapesHeld={:u}",
			passId, reinterpret_cast<const void*>(a_light), a_formID, statics, staticsOutside, meshes, collected, skipped, a_shapes.size());
		return;
	}

	tes->ForEachReference([&](RE::TESObjectREFR* a_ref) -> RE::BSContainer::ForEachResult {
		if (a_ref->IsDisabled())
			return RE::BSContainer::ForEachResult::kContinue;

		auto* base = a_ref->GetBaseObject();
		if (!base || !base->Is(RE::FormType::Static))
			return RE::BSContainer::ForEachResult::kContinue;
		++statics;

		auto* root = a_ref->Get3D();
		if (!root || !touches(root->worldBound)) {
			++staticsOutside;
			return RE::BSContainer::ForEachResult::kContinue;
		}

		auto* stat = base->As<RE::TESObjectSTAT>();
		const char* model = stat ? stat->GetModel() : nullptr;
		if (!model)
			model = "<none>";

		const auto refFormID = a_ref->GetFormID();
		const auto statFormID = base->GetFormID();
		const auto rootBound = root->worldBound;

		std::uint32_t refCollected = 0, refSkipped = 0;

		RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* a_geometry) -> RE::BSVisit::BSVisitControl {
			auto* tri = a_geometry->AsTriShape();
			const auto& runtime = a_geometry->GetGeometryRuntimeData();
			const auto triData = tri ? tri->GetTrishapeRuntimeData() : RE::BSTriShape::TRISHAPE_RUNTIME_DATA{};
			const auto* renderer = runtime.rendererData;
			const std::uint32_t stride = renderer ? renderer->vertexDesc.GetSize() : 0u;
			const bool vb = renderer && renderer->vertexBuffer != nullptr;
			const bool ib = renderer && renderer->indexBuffer != nullptr;
			const bool vv = renderer && renderer->rawVertexData != nullptr;
			const bool iv = renderer && renderer->rawIndexData != nullptr;

			const bool alpha = runtime.alphaProperty.get() != nullptr;
			std::uint16_t alphaFlags = 0;
			bool alphaTest = false;
			bool alphaBlend = false;
			if (alpha) {
				auto* ap = runtime.alphaProperty.get();
				alphaFlags = ap->alphaFlags;
				alphaTest = ap->GetAlphaTesting();
				alphaBlend = ap->GetAlphaBlending();
			}

			const bool skinned = runtime.skinInstance.get() != nullptr;
			const bool inside = touches(a_geometry->worldBound);

			const char* reason = nullptr;
			if (!tri)
				reason = "not-tri-shape";
			else if (!inside)
				reason = "outside-light-bounds";
			else if (!renderer)
				reason = "no-renderer-data";
			else if (skinned)
				reason = "skinned";
			else if (alpha)
				reason = "alpha-property";

			const char* shape = tri ? tri->name.c_str() : a_geometry->name.c_str();
			if (!shape || !*shape)
				shape = "<unnamed>";

			const auto& center = a_geometry->worldBound.center;

			logger::info("[PO pass {:u}] {} ref=0x{:08X} stat=0x{:08X} model={} shape={} bound=({:f},{:f},{:f},r={:f}) tris={:u} verts={:u} stride={:u} vb={:d} ib={:d} vv={:d} iv={:d} alphaFlags=0x{:04X} alphaTest={:d} alphaBlend={:d} skinned={:d} renderer={:d} inside={:d} result={:s} skip={}",
				passId, reason ? "SKIP" : "COLLECT", refFormID, statFormID, model, shape,
				center.x, center.y, center.z, a_geometry->worldBound.radius,
				triData.triangleCount, triData.vertexCount, stride,
				static_cast<unsigned>(vb), static_cast<unsigned>(ib), static_cast<unsigned>(vv), static_cast<unsigned>(iv),
				alphaFlags, static_cast<unsigned>(alphaTest), static_cast<unsigned>(alphaBlend),
				static_cast<unsigned>(skinned), static_cast<unsigned>(renderer != nullptr), static_cast<unsigned>(inside),
				reason ? "skip" : "collect", reason ? reason : "-");

			++meshes;
			if (reason) {
				++skipped;
				++refSkipped;
			} else {
				a_shapes.emplace_back(tri);
				++collected;
				++refCollected;
			}
			return RE::BSVisit::BSVisitControl::kContinue;
		});

		logger::info("[PO pass {:u}] REFDONE ref=0x{:08X} stat=0x{:08X} model={} pos=({:f},{:f},{:f}) rootBound=({:f},{:f},{:f},r={:f}) dist={:f} meshes={:u} collected={:u} skipped={:u}",
			passId, refFormID, statFormID, model,
			rootBound.center.x, rootBound.center.y, rootBound.center.z, rootBound.radius,
			rootBound.center.GetDistance(pos),
			refCollected + refSkipped, refCollected, refSkipped);

		return RE::BSContainer::ForEachResult::kContinue;
	});

	logger::info("[PO pass {:u}] TARGET end light={:p} form=0x{:08X} pos=({:f},{:f},{:f}) radius={:f} statics={:u} staticsOutside={:u} meshes={:u} collected={:u} skipped={:u} shapesHeld={:u}",
		passId, reinterpret_cast<const void*>(a_light), a_formID, pos.x, pos.y, pos.z, a_radius,
		statics, staticsOutside, meshes, collected, skipped, a_shapes.size());
}