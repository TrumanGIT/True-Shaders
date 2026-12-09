#include "PointLightOcclusion.h"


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
	logger::info("[PO] {} pass {}",
		a_enabled ? "enabled (re-collecting)" : "disabled (releasing shapes)",
		passId);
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
	target.radius = a_radius;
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

bool PointLightOcclusion::GetCollection(Collection& a_out) const
{
	a_out = {};

	const Target* best = nullptr;
	for (const auto& entry : targets) {
		const Target& target = entry.second;
		if (target.shapes.empty())
			continue;
		if (!best || target.shapes.size() > best->shapes.size()) {
			best = &target;
			a_out.light = entry.first;
			a_out.radius = target.radius;
			a_out.passId = passId;
			a_out.shapes = target.shapes;
		}
	}

	return !a_out.shapes.empty();
}


void PointLightOcclusion::CollectTarget(
	const RE::NiLight* a_light,
	RE::FormID a_formID,
	float a_radius,
	eastl::vector<RE::NiPointer<RE::BSTriShape>>& a_shapes)
{
	const auto pos = a_light->world.translate;
	const auto touches = [&pos, a_radius](const RE::NiBound& a_bound) {
		return Touches(pos, a_radius, a_bound);
	};

	std::uint32_t statics = 0, staticsOutside = 0;
	std::uint32_t meshes = 0, collected = 0, skipped = 0;

	auto* lighForm = RE::TESForm::LookupByID(a_formID);
	auto* ligh = lighForm ? lighForm->As<RE::TESObjectLIGH>() : nullptr;
	const std::uint32_t rawFlags = ligh ? ligh->data.flags.underlying() : 0u;

	logger::info(
		"[PO pass {}] TARGET begin light={} form=0x{:08X} pos=({},{},{}) radius={} rawFlags=0x{:08X} ({}) bit18={}",
		passId, fmt::ptr(a_light),
		static_cast<std::uint32_t>(a_formID),
		pos.x, pos.y, pos.z, a_radius,
		rawFlags, rawFlags, (rawFlags >> 18) & 1u);

	auto* tes = RE::TES::GetSingleton();
	if (!tes) {
		logger::info("[PO pass {}] TARGET end: TES unavailable", passId);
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
		const float distance = rootBound.center.GetDistance(pos);

		std::uint32_t refCollected = 0, refSkipped = 0;

		RE::BSVisit::TraverseScenegraphGeometries(
			root,
			[&](RE::BSGeometry* a_geometry) -> RE::BSVisit::BSVisitControl {
				auto* tri = a_geometry->AsTriShape();
				const auto& runtime = a_geometry->GetGeometryRuntimeData();
				const auto triData = tri ? tri->GetTrishapeRuntimeData() : RE::BSTriShape::TRISHAPE_RUNTIME_DATA{};

				auto* renderer = runtime.rendererData;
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

				logger::info(
					"[PO pass {}] {} ref=0x{:08X} stat=0x{:08X} model={} shape={} bound=({},{},{},r={}) tris={} verts={} stride={} vb={} ib={} vv={} iv={} alphaFlags=0x{:04X} alphaTest={} alphaBlend={} skinned={} renderer={} inside={} result={} skip={}",
					passId,
					reason ? "SKIP" : "COLLECT",
					static_cast<std::uint32_t>(refFormID),
					static_cast<std::uint32_t>(statFormID),
					model, shape,
					center.x, center.y, center.z,
					a_geometry->worldBound.radius,
					static_cast<unsigned>(triData.triangleCount),
					static_cast<unsigned>(triData.vertexCount),
					stride,
					static_cast<unsigned>(vb),
					static_cast<unsigned>(ib),
					static_cast<unsigned>(vv),
					static_cast<unsigned>(iv),
					static_cast<unsigned>(alphaFlags),
					static_cast<unsigned>(alphaTest),
					static_cast<unsigned>(alphaBlend),
					static_cast<unsigned>(skinned),
					static_cast<unsigned>(renderer != nullptr),
					static_cast<unsigned>(inside),
					reason ? "skip" : "collect",
					reason ? reason : "-");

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
		logger::info(
			"[PO pass {}] REFDONE ref=0x{:08X} stat=0x{:08X} model={} rootBound=({},{},{},r={}) dist={} meshes={} collected={} skipped={}",
			passId,
			static_cast<std::uint32_t>(refFormID),
			static_cast<std::uint32_t>(statFormID),
			model,
			rootBound.center.x, rootBound.center.y, rootBound.center.z,
			rootBound.radius,
			distance,
			refCollected + refSkipped,
			refCollected,
			refSkipped);

		return RE::BSContainer::ForEachResult::kContinue;
	});

	logger::info(
		"[PO pass {}] TARGET end light={} form=0x{:08X} pos=({},{},{}) radius={} statics={} staticsOutside={} meshes={} collected={} skipped={} shapesHeld={}",
		passId,
		fmt::ptr(a_light),
		static_cast<std::uint32_t>(a_formID),
		pos.x, pos.y, pos.z, a_radius,
		statics, staticsOutside, meshes, collected, skipped,
		static_cast<std::uint32_t>(a_shapes.size()));
}