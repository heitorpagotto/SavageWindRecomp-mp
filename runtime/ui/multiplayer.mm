// Multiplayer's F1 page, its overlay over the game picture (overhead names, map and minimap markers, join and leave
// notices) and the game's name font, all reached through runtime/ext.h (runtime/multiplayer.c registers them).
#ifdef SW_MULTIPLAYER
#include "../multiplayer.h"

#include "i18n.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "option_rows.h"
#include "quick_hint_font.h"
#include "ui_theme.h"
#include <algorithm>
#include <cfloat>
#include <stdio.h>
#include <string.h>
#include <vector>
extern "C" {
#include "../ext.h"
#include "../rt.h"
#include "../settings.h"
}

const char *multiplayer_status(const SwmpM1View &view) {
    if (!view.enabled) return tr("Off");
    if (!view.supported) return tr("Multiplayer is unavailable for this game build.");
    if (view.clipboard_error) return tr("Check the invite or reply on your clipboard.");
    if (view.failed) {
        switch (view.rejection) {
        case SWMP_REJECT_PROTOCOL: return tr("Incompatible multiplayer protocol");
        case SWMP_REJECT_BUILD: return tr("Incompatible game, Savage Wind, or mod build");
        case SWMP_REJECT_FEATURES: return tr("Required multiplayer features are unavailable");
        case SWMP_REJECT_FULL: return tr("Lobby is full");
        default: return tr("Multiplayer connection ended");
        }
    }
    if (view.direct == SWMP_DIRECT_INVITE) return tr("Send the invite and paste the reply.");
    if (view.joining && view.direct == SWMP_DIRECT_REPLY) return tr("Send the reply to the host.");
    if (view.direct == SWMP_DIRECT_EXPIRED) return tr("Create a new invite.");
    if (view.pending || view.joining || view.awaiting_peer)
        return tr("Connecting to multiplayer");
    if (swmp_session_peer_count(&view.session) > 1) return tr("Connected");
    return view.session.role == SWMP_ROLE_HOST ? tr("Waiting for players") : tr("Offline");
}

static int status_tone(const SwmpM1View &view) {
    if (!view.enabled) return UI_TONE_GREY;
    if (!view.supported || view.failed || view.clipboard_error) return UI_TONE_RED;
    if (swmp_session_peer_count(&view.session) > 1) return UI_TONE_GREEN;
    return view.pending || view.joining || view.awaiting_peer || view.direct != SWMP_DIRECT_IDLE ? UI_TONE_YELLOW
                                                                                                : UI_TONE_BLUE;
}

// F1 > Multiplayer (the window thread): the settings, then the lobby. Actions go to the window thread's session
// through swmp_m1_submit; the page only reads the copied view.
extern "C" void multiplayer_page_draw(bool in_game) {
    float scale = ImGui::GetFontSize() / 34;
    SwmpM1View view = swmp_m1_view();
    opt_begin("##multiplayer", scale);
    opt_section("Multiplayer");
    if (opt_toggle("Enable multiplayer", &view.enabled, false, "")) {
        swmp_m1_set_enabled(view.enabled);
        settings_save();
        view = swmp_m1_view();
    }
    bool sync_environment = settings_multiplayer_sync_environment();
    if (!view.enabled || !view.supported) opt_disable_next();
    if (opt_toggle("Sync host time and weather", &sync_environment, true, "")) {
        settings_multiplayer_set_sync_environment(sync_environment);
        settings_save();
    }
    bool sync_enemies = settings_multiplayer_sync_enemies();
    if (!view.enabled || !view.supported) opt_disable_next();
    if (opt_toggle("Sync enemies", &sync_enemies, true, "")) {
        settings_multiplayer_set_sync_enemies(sync_enemies);
        settings_save();
    }
    bool pvp = settings_multiplayer_pvp();
    if (!view.enabled || !view.supported) opt_disable_next();
    if (opt_toggle("Players can damage each other (PvP)", &pvp, false,
                   "The host's choice decides. Off: players and their bombs and arrows can't hurt each other.")) {
        settings_multiplayer_set_pvp(pvp);
        settings_save();
    }
    bool show_names = settings_multiplayer_show_names();
    if (!view.enabled || !view.supported) opt_disable_next();
    if (opt_toggle("Show overhead player names", &show_names, true, "")) {
        settings_multiplayer_set_show_names(show_names);
        settings_save();
    }

    opt_section("Multiplayer status");
    ImGui::Dummy(ImVec2(0, 4 * scale));
    ui_pill(multiplayer_status(view), status_tone(view), scale * 2);
    ImGui::Dummy(ImVec2(0, 4 * scale));
    if (view.enabled && view.supported && in_game) {
        if (!view.pending && !view.joining && view.session.state == SWMP_SESSION_OFFLINE) {
            char *name = settings_multiplayer_name();
            if (opt_text("Player name", name, SWMP_PLAYER_NAME_SIZE, "", "")) settings_save();
            if (opt_button("Host lobby", "Send the invite and paste the reply.")) swmp_m1_submit(SWMP_M1_HOST, name);
            if (opt_button("Paste invite and join", "Send the reply to the host."))
                swmp_m1_submit(SWMP_M1_JOIN, name);
        } else {
            if (swmp_m1_can(&view, SWMP_M1_COPY) &&
                opt_button(view.joining ? "Copy reply" : "Copy invite code",
                           view.joining ? "Send the reply to the host." : "Send the invite and paste the reply."))
                swmp_m1_submit(SWMP_M1_COPY, nullptr);
            if (swmp_m1_can(&view, SWMP_M1_PASTE_REPLY) &&
                opt_button("Paste reply", "Check the invite or reply on your clipboard."))
                swmp_m1_submit(SWMP_M1_PASTE_REPLY, nullptr);
            if (swmp_m1_can(&view, SWMP_M1_NEW_INVITE) && opt_button("New invite", "Create a new invite."))
                swmp_m1_submit(SWMP_M1_NEW_INVITE, nullptr);
            for (unsigned i = 0; i < SWMP_MAX_PEERS; i++) {
                if (view.session.peers[i].state != SWMP_PEER_READY) continue;
                char hearts[32] = "";
                if (view.health_known & (1u << i))
                    snprintf(hearts, sizeof hearts, "%s %g", tr("Hearts"), view.health_q4[i] / 4.0);
                ImGui::PushID((int)i);
                opt_action(view.session.peers[i].name, hearts, "", false);
                ImGui::PopID();
            }
            if (swmp_m1_can(&view, SWMP_M1_START) && opt_button("Start lobby", "")) swmp_m1_submit(SWMP_M1_START, nullptr);
            bool cancel = view.joining || view.session.state == SWMP_SESSION_OFFLINE;
            if (opt_button(cancel ? "Cancel" : "Leave lobby", "")) swmp_m1_submit(SWMP_M1_LEAVE, nullptr);
        }
    }
    opt_end();
}

// The game's NormalS_00 letters for the overhead names, as PaNoticeZ_00 shows the stock overhead name
static ImFont *g_name_font;

extern "C" void multiplayer_fonts_add(ImFontAtlas *atlas) {
    std::vector<unsigned> chars;
    for (unsigned c = 0x20; c < 0x7f; c++) chars.push_back(c);
    for (unsigned c = 0xa0; c < 0x250; c++) chars.push_back(c);  // (Latin-1 and Latin Extended: most lobby names)
    for (unsigned c = 0x370; c < 0x530; c++) chars.push_back(c);  // (Greek and Cyrillic)
    static const char *const fonts[] = {"NormalS_00.bffnt"};
    game_fonts_add(atlas, fonts, 1, chars.data(), (int)chars.size(), &g_name_font);
}

static void overhead_name_draw(ImDrawList *draw, ImFont *font, const char *name, ImVec2 point, float scale) {
    for (const char *p = name; font && *p;) {
        unsigned code;
        int bytes = ImTextCharFromUtf8(&code, p, nullptr);
        if (!bytes || code > IM_UNICODE_CODEPOINT_MAX || !font->FindGlyphNoFallback((ImWchar)code)) {
            font = nullptr;
            break;
        }
        p += bytes;
    }
    // Match the proportions and slant of the game's PaNoticeZ name pane.
    float width = font ? 0.8f : 1.0f;
    float size = font ? std::max(18.0f, 45 * scale) : std::max(13.0f, 24 * scale);
    if (!font) font = ImGui::GetFont();
    const ImVec2 text = font->CalcTextSizeA(size, FLT_MAX, 0, name);
    const ImVec2 pos(point.x - text.x * 0.5f, point.y - size - std::max(7.0f, 23 * scale));
    auto label = [&](ImVec2 at, ImU32 color) {
        int first = draw->VtxBuffer.Size;
        draw->AddText(font, size, at, color, name);
        float center = at.x + text.x * 0.5f;
        for (int i = first; i < draw->VtxBuffer.Size; i++) {
            ImVec2 &v = draw->VtxBuffer[i].pos;
            v.x = center + (v.x - center) * width + (at.y + size * 0.5f - v.y) * 0.18f;
        }
    };
    label(ImVec2(pos.x + 1, pos.y + 1), IM_COL32(0, 0, 0, 110));
    label(pos, IM_COL32(250, 249, 235, 255));
}

static void indicators_draw(const SwmpIndicatorOverlay &overlay, float scale) {
    static const ImU32 colors[SWMP_MAX_PEERS] = {
        IM_COL32(84, 226, 242, 255), IM_COL32(255, 198, 81, 255), IM_COL32(170, 223, 106, 255),
        IM_COL32(255, 145, 165, 255), IM_COL32(173, 166, 255, 255), IM_COL32(113, 187, 255, 255),
        IM_COL32(255, 159, 105, 255), IM_COL32(100, 230, 177, 255),
    };
    ImDrawList *draw = ImGui::GetBackgroundDrawList();
    draw->PushClipRect(ImVec2(overlay.clip[0], overlay.clip[1]), ImVec2(overlay.clip[2], overlay.clip[3]), true);
    ImFont *font = ImGui::GetFont();
    const float size = std::max(13.0f, 21 * scale);
    for (unsigned i = 0; i < SWMP_MAX_PEERS; i++) {
        if (overlay.minimap_visible & (1u << i)) {
            const ImVec2 mark(overlay.minimap_points[i][0], overlay.minimap_points[i][1]);
            const float radius = std::max(2.5f, 5 * scale);
            draw->AddCircleFilled(mark, radius + 1, IM_COL32(15, 22, 28, 255));
            draw->AddCircleFilled(mark, radius, colors[i]);
        }
        if (!(overlay.visible & (1u << i))) continue;
        const ImVec2 point(overlay.points[i][0], overlay.points[i][1]);
        const char *name = overlay.names[i];
        if (!overlay.map) {
            // (the name font only while it is in the atlas: the menu builds it again for a language or other glyphs)
            ImFont *name_font = ImGui::GetIO().Fonts->Fonts.contains(g_name_font) ? g_name_font : nullptr;
            overhead_name_draw(draw, name_font, name, point, scale);
            continue;
        }
        const ImVec2 text = font->CalcTextSizeA(size, FLT_MAX, 0, name);
        const float radius = std::max(4.0f, 7 * scale), pad = 4 * scale;
        draw->AddCircleFilled(point, radius + 1.5f, IM_COL32(15, 22, 28, 255));
        draw->AddCircleFilled(point, radius, colors[i]);
        const ImVec2 label(point.x + radius + 2 * pad, point.y - text.y * 0.5f);
        draw->AddRectFilled(ImVec2(label.x - pad, label.y - pad * 0.5f),
                            ImVec2(label.x + text.x + pad, label.y + text.y + pad * 0.5f),
                            IM_COL32(15, 22, 28, 220), pad);
        draw->AddText(font, size, label, IM_COL32_WHITE, name);
    }
    draw->PopClipRect();
}

// Join and leave notices: a card in the top right, in the F1 menu's colours
static void notices_draw(float scale) {
    SwmpNotice notices[SWMP_MAX_PEERS];
    size_t count = swmp_m1_notices(notices);
    if (!count) return;
    const float u = scale * 2;
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(size.x - 20 * scale, 20 * scale), ImGuiCond_Always, ImVec2(1, 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImGui::ColorConvertU32ToFloat4(UI_PANEL));
    ImGui::PushStyleColor(ImGuiCol_Border, ImGui::ColorConvertU32ToFloat4(UI_BORDER));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6 * u);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12 * u, 8 * u));
    ImGui::Begin("##multiplayer_notifications", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
                 ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav);
    for (size_t i = 0; i < count; i++) {
        const SwmpNotice &notice = notices[i];
        char text[160];
        if (notice.type == SWMP_NOTICE_LOCAL_LEFT) snprintf(text, sizeof text, "%s", tr("You disconnected from multiplayer"));
        else if (notice.type == SWMP_NOTICE_LEFT) snprintf(text, sizeof text, tr("[%s] disconnected from the game"), notice.name);
        else snprintf(text, sizeof text, tr("[%s] connected to the game"), notice.name);
        ui_icon_text(ICON_USERS, notice.type == SWMP_NOTICE_JOINED ? UI_GREEN : UI_MUTED, text, UI_TEXT);
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

extern "C" void multiplayer_overlay_draw(const RtOverlayFrame *frame) {
    if (frame->output) {
        SwmpIndicatorOverlay overlay = swmp_m1_indicator_overlay(frame->output, frame->view_projection);
        if (overlay.visible || overlay.minimap_visible) indicators_draw(overlay, frame->scale);
    }
    notices_draw(frame->scale);
}
#endif
