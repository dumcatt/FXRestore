#include "option_panel.h"
#include <cstdio>
#include <cstring>

namespace {

const char* GetPanelMcName(int optionId) {
    switch (optionId) {
    case 0:  return "panel_rate_style";
    case 1:  return "panel_headphone_volume";
    case 2:  return "panel_lane_speed";
    case 3:  return "panel_timing_sound";
    case 4:  return "panel_timing_graphs";
    case 5:  return "panel_early_late_style";
    case 6:  return "panel_ms_style";
    case 7:  return "panel_early_late_position";
    case 8:  return "panel_lane_preview";
    case 9:  return "panel_system_voice";
    case 10: return kfc7::IsOptionFlag26() ? "panel_link_usta" : "panel_link_konasute";
    case 11: return "panel_valkyrie_effect";
    case 12: return "panel_line_color_left";
    case 13: return "panel_line_color_right";
    case 14: return "panel_random_mirror";
    case 15: return "panel_premium_challenge";
    case 16: return "panel_s_ctitical";
    case 17: return "panel_early_late_color";
    case 18: return "panel_bg";
    case 19: return "panel_rank";
    case 20: return "panel_score_style";
    case 21: return "panel_target";
    case 22: return "panel_rate_style_ars";
    default: return "panel_lane_speed";
    }
}

void PopulateButtons(int optionId, std::vector<const char*>& out) {
    out.clear();
    switch (optionId) {
    case 0: // rate_style
        out = {"effective_usr", "excessive_usr", "excessive_ars_usr"};
        break;
    case 1: // headphone_volume
    case 3: // timing_sound
    case 4: // timing_graphs
        out = {"num_usr"};
        break;
    case 2: // lane_speed
        out = {"bar_usr", "bar_fix_usr"};
        break;
    case 5: // early_late_style
        out = {"critical_usr", "near_usr", "off_usr"};
        break;
    case 6: // ms_style
        out = {"all_usr", "critical_usr", "near_usr", "off_usr"};
        break;
    case 7: // early_late_position
        out = {"upper_plus_usr", "upper_usr", "standard_usr", "lower_usr", "off_usr"};
        break;
    case 8: // lane_preview
        out = {"preview_usr"};
        break;
    case 9:  // system_voice
    case 10: // link
    case 11: // valkyrie_effect
    case 16: // s_critical
    case 17: // early_late_color
    case 19: // rank
    case 22: // rate_style_ars
        out = {"on_usr", "off_usr"};
        break;
    case 12: // line_color_left
    case 13: // line_color_right
        out = {"brue_usr", "red_usr", "green_usr", "yellow_usr"};
        break;
    case 14: // random_mirror
        out = {"off_usr", "random_usr", "mirror_usr", "random_mirror_usr", "random_s_usr"};
        break;
    case 15: // premium_challenge
        out = {"off_usr", "target_usr", "puc_usr", "uc_usr"};
        break;
    case 18: // bg
        out = {"bg_100per_usr", "bg_75per_usr", "bg_50per_usr"};
        break;
    case 20: // score_style
        out = {"score_nomal_usr", "score_ex_usr"};
        break;
    case 21: // target
        out = {"matching_usr", "hiscore_usr", "s_usr", "aaa_plus_usr", "aaa_usr"};
        break;
    default:
        break;
    }
}

void AttachLaserButton(void* parentMc, void* ifsHandle, const char* childName, const char* mcName) {
    if (!parentMc || !ifsHandle) return;
    void* child = kfc7::FindChildMC(parentMc, childName);
    if (!child) return;
    kfc7::AttachMC(child, ifsHandle, mcName);
}

} // namespace

COptionPanel::COptionPanel(int optionId, int mode, void* optionIfsHandle)
    : m_optionId(optionId) {
    PopulateButtons(optionId, m_buttons);
    const char* mcName = GetPanelMcName(optionId);
    int prio = (mode == 2) ? 0x20 : 0x29;
    kfc7::CreateMovieClip(m_mc, optionIfsHandle, mcName, prio, false, false);

    if (m_mc.ptr) {
        void** vtbl = *reinterpret_cast<void***>(m_mc.ptr);
        if (vtbl) {
            // Set panel pivot/origin to center (3, 3) matching KFC6 0x21d990 -> vtbl[+0x58]
            using FnSetOrigin = void(__fastcall*)(void*, int, int);
            reinterpret_cast<FnSetOrigin>(vtbl[0x58 / 8])(m_mc.ptr, 3, 3);
        }

        // Hide sub-items if needed and setup font for numeric panels (1, 2, 3, 4)
        m_hasFont = (optionId >= 1 && optionId <= 4);
        int mcPrio = prio;
        if (vtbl) {
            // vtbl + 0x1a0 = slot 52: GetPriority() (matches KFC6 0x21d9c1 -> 0x613690)
            using FnGetPrio = int(__fastcall*)(void*);
            int queried = reinterpret_cast<FnGetPrio>(vtbl[0x1a0 / 8])(m_mc.ptr);
            if (queried > 0) mcPrio = queried;
        }
        int depth = 0xd2 - mcPrio;
        const char* fontTarget = (optionId == 2) ? "bar_usr/num_usr" : "num_usr";
        kfc7::InitKazariFont(m_font, m_hasFont ? m_mc.ptr : nullptr, fontTarget, depth);

        if (m_hasFont) {
            void* numChild = kfc7::FindChildMC(m_mc.ptr, "num_usr");
            if (numChild) kfc7::SetChildMcVisible(numChild, false);
        }

        // Laser color panels attach colored button MovieClips
        if (optionId == 12 || optionId == 13) {
            AttachLaserButton(m_mc.ptr, optionIfsHandle, "brue_usr", "button_blue");
            AttachLaserButton(m_mc.ptr, optionIfsHandle, "red_usr", "button_red");
            AttachLaserButton(m_mc.ptr, optionIfsHandle, "green_usr", "button_green");
            AttachLaserButton(m_mc.ptr, optionIfsHandle, "yellow_usr", "button_yellow");
        }
    }

    Refresh(true);
}

COptionPanel::~COptionPanel() {
    m_mc.Reset();
}

void COptionPanel::SetVisible(bool visible) {
    if (!m_mc.ptr) return;
    int h = kfc7::GetMcRootHandle(m_mc.ptr);
    if (h > 0) {
        kfc7::AfpSetAlpha(h, visible ? 1.0f : 0.0f);
        kfc7::AfpPlay(h, 1, visible ? 1 : 0);
    }
    kfc7::SetVisible(m_mc.ptr, visible);
}

void COptionPanel::SetFrameLabel(const char* label) {
    if (!m_mc.ptr || !label) return;
    int h = kfc7::GetMcHandle(m_mc.ptr);
    if (h > 0) kfc7::AfpSetFrameLabel(h, label);
}

void COptionPanel::PlayIn() {
    if (!m_mc.ptr) return;
    int mcH = kfc7::GetMcHandle(m_mc.ptr);
    if (mcH > 0) {
        kfc7::AfpResetPlay(mcH);
        kfc7::AfpGotoAndPlay(mcH, "in");
    }
    int rootH = kfc7::GetMcRootHandle(m_mc.ptr);
    if (rootH > 0) {
        kfc7::AfpSetAlpha(rootH, 1.0f);
        kfc7::AfpPlay(rootH, 1, 1);
    }
    kfc7::SetVisible(m_mc.ptr, true);
    Refresh(true);
}

void COptionPanel::PlayOut() {
    if (!m_mc.ptr) return;
    // Matches KFC6 0x1ce6a0..0x1ce6b3: numeric panels 1, 3, 4 skip "out" label playback
    if (m_optionId == 1 || m_optionId == 3 || m_optionId == 4) return;
    int mcH = kfc7::GetMcHandle(m_mc.ptr);
    if (mcH > 0) {
        kfc7::AfpGotoAndPlay(mcH, "out");
    }
}

void COptionPanel::SetPosition(float x, float y) {
    if (!m_mc.ptr) return;
    void** vtbl = *reinterpret_cast<void***>(m_mc.ptr);
    using FnSetPos = void(__fastcall*)(void*, int, int);
    reinterpret_cast<FnSetPos>(vtbl[0x48 / 8])(m_mc.ptr, static_cast<int>(x), static_cast<int>(y));
}

void COptionPanel::SetScale(float sx, float sy, float sz) {
    if (!m_mc.ptr) return;
    void** vtbl = *reinterpret_cast<void***>(m_mc.ptr);
    using FnSetScale = void(__fastcall*)(void*, float, float, float, float);
    reinterpret_cast<FnSetScale>(vtbl[0xa0 / 8])(m_mc.ptr, sx, sy, sz, 1.0f);
}

void COptionPanel::SetSelectedButton(int btnIdx) {
    if (!m_mc.ptr || m_buttons.empty()) return;
    int rootH = kfc7::GetMcRootHandle(m_mc.ptr);
    if (rootH < 0) return;

    for (size_t i = 0; i < m_buttons.size(); ++i) {
        int ch = kfc7::AfpFindChild(rootH, m_buttons[i]);
        while (ch >= 0) {
            kfc7::AfpSetFrameLabel(ch, "no_select");
            ch = kfc7::AfpNextSibling(ch, 6);
        }
    }
    if (btnIdx >= 0 && btnIdx < static_cast<int>(m_buttons.size())) {
        int ch = kfc7::AfpFindChild(rootH, m_buttons[btnIdx]);
        while (ch >= 0) {
            kfc7::AfpSetFrameLabel(ch, "select");
            ch = kfc7::AfpNextSibling(ch, 6);
        }
    }
}

void COptionPanel::SetButtonOn(int btnIdx) {
    if (!m_mc.ptr || m_buttons.empty()) return;
    for (size_t i = 0; i < m_buttons.size(); ++i) {
        char path[64]{};
        std::snprintf(path, sizeof(path), "%s/on_usr", m_buttons[i]);
        kfc7::SetChildVisible(m_mc.ptr, path, static_cast<int>(i) == btnIdx);
    }
}

void COptionPanel::SetEarlyLateColorTitle(bool isOn) {
    if (!m_mc.ptr) return;
    void* titleMc = kfc7::FindChildMC(m_mc.ptr, "title_usr");
    if (titleMc) {
        kfc7::SetChildMcTextureByName(
            titleMc,
            isOn ? "mainop_panel_early_late_color_on"
                 : "mainop_panel_early_late_color_off");
    }
}

void COptionPanel::UpdateBarAndFont(int val) {
    if (!m_mc.ptr) return;
    char text[128]{};

    if (m_optionId == 1) { // headphone_volume (1..10)
        kfc7::SetVisible(m_mc.ptr, val != 0);
        if (val > 0) {
            int mcH = kfc7::GetMcHandle(m_mc.ptr);
            int fMin = 0, fMax = 0;
            kfc7::AfpGetLabelFrame(mcH, "vol_01", &fMin);
            kfc7::AfpGetLabelFrame(mcH, "vol_10", &fMax);
            int frame = fMin + ((fMax - fMin) * (val - 1)) / 9;
            if (frame < fMin) frame = fMin;
            if (frame > fMax) frame = fMax;
            kfc7::SetFrameAlt(m_mc.ptr, frame);
            std::snprintf(text, sizeof(text), "[f:11][ol:6][olc:000000][c:FFFFFF][sz:32]%d", val);
            kfc7::SetKazariText(m_font, text);
        }
        return;
    }

    if (m_optionId == 2) { // lane_speed (50..1000)
        void* barMc = kfc7::FindChildMC(m_mc.ptr, "bar_usr");
        if (barMc) {
            int barH = kfc7::GetChildMcHandle(barMc);
            int fMin = 0, fMax = 0;
            kfc7::AfpGetLabelFrame(barH, "min", &fMin);
            kfc7::AfpGetLabelFrame(barH, "max", &fMax);
            int frame = fMin + ((fMax - fMin) * (val - 100)) / 900;
            if (frame < fMin) frame = fMin;
            if (frame > fMax) frame = fMax;
            kfc7::SetFrame(barMc, frame);
        }
        int whole = val / 100;
        int frac = val % 100;
        if (frac < 0) frac = -frac;
        std::snprintf(text, sizeof(text), "[f:11][ol:6][olc:000000][c:FFFFFF][sz:32]%d.%02d", whole, frac);
        kfc7::SetKazariText(m_font, text);

        // Favorite marker on bar_fix_usr
        int fav = kfc7::GetHiSpeedFavorite();
        void* fixMc = kfc7::FindChildMC(m_mc.ptr, "bar_fix_usr");
        if (fixMc) {
            kfc7::SetChildMcVisible(fixMc, fav != 0);
            if (fav != 0) {
                int fixH = kfc7::GetChildMcHandle(fixMc);
                int fMin = 0, fMax = 0;
                kfc7::AfpGetLabelFrame(fixH, "min", &fMin);
                kfc7::AfpGetLabelFrame(fixH, "max", &fMax);
                int frame = fMin + ((fMax - fMin) * (fav - 100)) / 900;
                if (frame < fMin) frame = fMin;
                if (frame > fMax) frame = fMax;
                kfc7::SetFrame(fixMc, frame);
            }
        }
        return;
    }

    if (m_optionId == 3 || m_optionId == 4) { // timing_sound / timing_graphs
        bool isNew = (m_optionId == 4) ? kfc7::IsTimingVisualNew() : kfc7::IsTimingAudioNew();
        int lo = isNew ? -64 : -16;
        int hi = isNew ? 64 : 16;
        int mcH = kfc7::GetMcHandle(m_mc.ptr);
        int fMin = 0, fMax = 0;
        kfc7::AfpGetLabelFrame(mcH, "min", &fMin);
        kfc7::AfpGetLabelFrame(mcH, "max", &fMax);
        int frame = fMin + ((fMax - fMin) * (val - lo)) / (hi - lo);
        if (frame < fMin) frame = fMin;
        if (frame > fMax) frame = fMax;
        kfc7::SetFrameAlt(m_mc.ptr, frame);

        const char* unit = isNew ? "ms" : "";
        if (val > 0) {
            std::snprintf(text, sizeof(text), "[f:11][ol:6][c:FFFFFF][sz:32][olc:000000]+%d%s", val, unit);
        } else {
            std::snprintf(text, sizeof(text), "[f:11][ol:6][c:FFFFFF][sz:32][olc:000000]%d%s", val, unit);
        }
        kfc7::SetKazariText(m_font, text);
    }
}

void COptionPanel::Update(bool isSelected) {
    m_isSelected = isSelected;
    if (!m_mc.ptr) return;

    int val = kfc7::GetOptionValue(m_optionId);
    if (val != m_cachedValue) {
        m_cachedValue = val;
        if (m_optionId >= 1 && m_optionId <= 4) {
            UpdateBarAndFont(val);
        } else if (m_optionId == 12 || m_optionId == 13) {
            SetSelectedButton(val);
        } else if (m_optionId == 17) {
            SetEarlyLateColorTitle(val != 0);
        }
    }

    if (m_optionId == 2) {
        // Keep favorite marker synced when toggled via BT-A + BT-B or other triggers
        int fav = kfc7::GetHiSpeedFavorite();
        void* fixMc = kfc7::FindChildMC(m_mc.ptr, "bar_fix_usr");
        if (fixMc) {
            kfc7::SetChildMcVisible(fixMc, fav != 0);
            if (fav != 0) {
                int fixH = kfc7::GetChildMcHandle(fixMc);
                int fMin = 0, fMax = 0;
                kfc7::AfpGetLabelFrame(fixH, "min", &fMin);
                kfc7::AfpGetLabelFrame(fixH, "max", &fMax);
                int frame = fMin + ((fMax - fMin) * (fav - 100)) / 900;
                if (frame < fMin) frame = fMin;
                if (frame > fMax) frame = fMax;
                kfc7::SetFrame(fixMc, frame);
            }
        }
    }

    // Keep active option highlighted on all panels (matches KFC6 SetButtonOn)
    if (m_optionId == 0) {
        bool maxxiveAvail = kfc7::IsPremiumTime() && (kfc7::GetOptionValue(16) == 0);
        kfc7::SetChildVisible(m_mc.ptr, "excessive_ars_usr", maxxiveAvail);
        kfc7::SetChildVisible(m_mc.ptr, "text_excessive_ars_usr", maxxiveAvail);
        // Swap legacy "EXCESSIVE + ARS" text texture to "MAXXIVE" (matches KFC6 0x21e3e6..0x21e409)
        void* textMc = kfc7::FindChildMC(m_mc.ptr, "text_excessive_ars_usr");
        if (textMc) {
            kfc7::SetChildMcTextureByName(textMc, "mainop_text_ultra");
        }
        int eff = kfc7::GetRateStyleEffective();
        if (eff == 2 && !maxxiveAvail) {
            eff = 1;
        }
        SetButtonOn(eff);
    } else if (m_optionId == 8) {
        kfc7::SetChildVisible(m_mc.ptr, "preview_usr/on_usr", false);
    } else if (m_optionId == 17) {
        SetButtonOn(m_cachedValue == 0 ? 1 : 0);
    } else if (!(m_optionId >= 1 && m_optionId <= 4) && m_optionId != 12 && m_optionId != 13) {
        SetButtonOn(m_cachedValue);
    }
}

void COptionPanel::Refresh(bool force) {
    if (force) m_cachedValue = -1000000;
    Update(m_isSelected);
}

void COptionPanel::DrawFont() {
    if (m_hasFont && m_mc.ptr) {
        kfc7::UpdateKazariFont(m_font);
        kfc7::DrawKazariFont(m_font);
    }
}

void COptionPanel::LogFontDebug() const {
    const uint8_t* r = m_font.raw;
    uint8_t f60 = r[0x60];
    uint8_t f61 = r[0x61];
    void* childPtr = *reinterpret_cast<void* const*>(r + 0x70);
    float x = *reinterpret_cast<const float*>(r + 0x08);
    float y = *reinterpret_cast<const float*>(r + 0x0c);
    float alpha = *reinterpret_cast<const float*>(r + 0x34);
    int32_t alphaInt = *reinterpret_cast<const int32_t*>(r + 0x48);
    int32_t depth = *reinterpret_cast<const int32_t*>(r + 0x24);
    const char* txt = reinterpret_cast<const char*>(r + 0x11c);
    kfc7::LogMsg("FontDebug(opt=%d): f60=%u f61=%u child=%p pos=(%.1f,%.1f) a=%.2f aInt=%d depth=%d txt='%s'",
                 m_optionId, f60, f61, childPtr, x, y, alpha, alphaInt, depth, txt);
}
