// The Mods page body, shared by the start screen's Mods page and the in-game menu's Mods page (see mods.h).
#include <ctype.h>
#include <stdio.h>
#include <string>

#include "imgui.h"

extern "C" {
#include "../paths.h"
#include "mods.h"
#include "mods/mods_manager.h"
}

// The state lives in mods.h so both surfaces show the same thing. A downloaded mod is never bundled or executed by
// the UI.
ModsSource g_mods_source = {false};
const char *mods_not_available() { return "Mods need network. Mods will appear here when available."; }

void mods_tab_draw(float sc) {
    static bool inited = false;
    if (!inited && rt_data_root()) { mods_manager_init(rt_data_root()); inited = true; }
    static int page = 0;  // 0 Browse, 1 Installed
    static char mods_search[128] = "";
    ModsSnapshot snap;
    mods_manager_snapshot(&snap);
    g_mods_source.available = snap.browse_n > 0;

    if (ImGui::Button("Browse")) page = 0;
    ImGui::SameLine();
    if (ImGui::Button("Installed")) page = 1;
    ImGui::SameLine();
    ImGui::BeginDisabled(snap.busy);
    if (ImGui::Button("Refresh")) mods_manager_refresh();
    ImGui::EndDisabled();
    ImGui::Spacing();

    if (snap.error[0]) ImGui::TextColored(ImVec4(1.0f, 0.62f, 0.55f, 1), "%s", snap.error);
    if (snap.busy) {
        ImGui::TextWrapped("%s", snap.status);
        float frac = snap.total ? (float)((double)snap.done / (double)snap.total) : 0.0f;
        ImGui::ProgressBar(frac, ImVec2(-1, 0));
        if (ImGui::Button("Cancel")) mods_manager_cancel();
        ImGui::Spacing();
    }
    if (page == 0) {
        ImGui::InputTextWithHint("##mods_search", "Search", mods_search, sizeof mods_search);
        std::string needle = mods_search;
        for (char &c : needle) c = (char)tolower((unsigned char)c);
        ImGui::BeginChild("##mods_browse", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_NavFlattened);
        if (!snap.browse_n && !snap.busy) ImGui::TextDisabled("Press Refresh to load mods.");
        for (int i = 0; i < snap.browse_n; i++) {
            const ModsUiItem &m = snap.browse[i];
            std::string title = m.title;
            for (char &c : title) c = (char)tolower((unsigned char)c);
            if (!needle.empty() && title.find(needle) == std::string::npos) continue;
            ImGui::BeginGroup();
            ImGui::TextWrapped("%s", m.title);
            ImGui::TextDisabled("%s", m.file);
            if (m.installed) ImGui::TextColored(ImVec4(0.70f, 0.86f, 0.70f, 1), "Installed");
            ImGui::EndGroup();
            ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x - 100 * sc);
            ImGui::BeginDisabled(snap.busy || m.installed);
            if (ImGui::Button((std::string("Install##") + std::to_string(i)).c_str(), ImVec2(96 * sc, 0)))
                mods_manager_install(i);
            ImGui::EndDisabled();
            ImGui::Separator();
        }
        ImGui::EndChild();
    } else {
        ImGui::BeginChild("##mods_installed", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_NavFlattened);
        if (!snap.installed_n) ImGui::TextDisabled("No mods installed.");
        for (int i = 0; i < snap.installed_n; i++) {
            const ModsUiItem &m = snap.installed[i];
            ImGui::TextWrapped("%s%s", m.title, m.enabled ? "" : " (off)");
            ImGui::TextDisabled("%s", m.name);
            ImGui::BeginDisabled(snap.busy);
            if (ImGui::Button((std::string(m.enabled ? "Turn off##" : "Turn on##") + m.name).c_str()))
                mods_manager_toggle(m.name, !m.enabled);
            ImGui::SameLine();
            if (ImGui::Button((std::string("Remove##") + m.name).c_str())) mods_manager_remove(m.name);
            ImGui::EndDisabled();
            ImGui::Separator();
        }
        ImGui::EndChild();
        ImGui::Spacing();
        ImGui::TextDisabled("Enable, disable and install need a game restart.");
    }
}
