#include "LightBleedFix.h"

#include <imgui.h>

void LightBleedFix::DrawSettings()
{
	ImGui::TextWrapped(
		"This feature provides compatibility with the Light Bleed Fix SKSE plugin, which stops flagged point lights from lighting through static geometry. "
		"Its settings live in the plugin's own menu. This feature is only active when the Light Bleed Fix plugin is installed.");
}

void LightBleedFix::PostPostLoad()
{
	// Every SKSE plugin has loaded by now and the shader disk cache has not been validated yet,
	// so installing or removing the plugin invalidates the cache through regular feature validation.
	if (loaded && GetModuleHandleW(L"LightBleedFix.dll") == nullptr) {
		loaded = false;
		failedLoadedMessage = "Light Bleed Fix is not installed, compatibility is disabled.";
		logger::info("[Light Bleed Fix] plugin not detected, compatibility disabled");
	} else {
		logger::info("[Light Bleed Fix] plugin detected, compatibility enabled");
	}
}
