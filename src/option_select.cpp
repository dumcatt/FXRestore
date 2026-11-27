#include "option_select.h"
#include <cmath>
#include <cstdio>

namespace {

const char* GetInfoImageName(int optionId) {
    switch (optionId) {
    case 0:  return "mainop_info_rate_style";
    case 1:  return "mainop_info_headphone_volume";
    case 2:  return "mainop_info_lane_speed";
    case 3:  return "mainop_info_timing_sound";
    case 4:  return "mainop_info_timing_graphs";
    case 5:  return "mainop_info_early_late_style";
    case 6:  return "mainop_info_ms_style";
    case 7:  return "mainop_info_early_late_position";
    case 8:  return "mainop_info_lane_preview";
    case 9:  return "mainop_info_system_voice";
    case 10: return kfc7::IsOptionFlag26() ? "mainop_info_link_usta" : "mainop_info_link_konasute";
    case 11: return "mainop_info_valkyrie_effect";
    case 12: return "mainop_info_line_color_left";
    case 13: return "mainop_info_line_color_right";
    case 14: return "mainop_info_random_mirror";
    case 15: return "mainop_info_challenge";
    case 16: return "mainop_info_s_critical";
    case 17: return "mainop_info_early_late_color";
    case 18: return "mainop_info_bg";
    case 19: return "mainop_info_rank";
    case 20: return "mainop_info_score_style";
    case 21: return "mainop_info_target";
    case 22: return "mainop_info_rate_style_ars";
    default: return nullptr;
    }
}

void SetAllChildrenVisible(void* rootMc, bool visible) {
    if (!rootMc) return;
    static const char* kSlotNames[5] = {
        "select_panel_usr", "panel01_usr", "panel02_usr", "panel03_usr", "panel04_usr"
    };
    int rootH = kfc7::GetMcRootHandle(rootMc);
    if (rootH < 0) return;
    for (const char* name : kSlotNames) {
        int ch = kfc7::AfpFindChild(rootH, name);
        while (ch >= 0) {
            kfc7::AfpSetVisible(ch, visible);
            ch = kfc7::AfpNextSibling(ch, 6);
        }
    }
}

} // namespace

void CTextureCache::PreloadAll() {
    Clear();
    const char* lang = kfc7::GetLangCode();
    char path[260]{};

    for (int id = 0; id <= 22; ++id) {
        const char* img = GetInfoImageName(id);
        if (!img) continue;
        kfc7::GameSharedPtr tex{};
        std::snprintf(path, sizeof(path), "data/graphics/ver06/option_%s/%s.png", lang, img);
        if (!kfc7::LoadPngTexture(tex, path)) {
            std::snprintf(path, sizeof(path), "data/graphics/ver06/option_ja/%s.png", img);
            kfc7::LoadPngTexture(tex, path);
        }
        if (tex.ptr) {
            m_textures[id].AssignCopy(tex);
        }
        tex.Reset();
    }
    kfc7::LogMsg("CTextureCache preloaded %zu info PNGs (lang=%s)", m_textures.size(), lang);
}

void CTextureCache::Clear() {
    for (auto& kv : m_textures) {
        kv.second.Reset();
    }
    m_textures.clear();
}

const kfc7::GameSharedPtr* CTextureCache::Get(int optionId) const {
    auto it = m_textures.find(optionId);
    if (it == m_textures.end()) return nullptr;
    return &it->second;
}

COptionSelect::COptionSelect(int mode, void* lanePreview, void* optionIfsHandle, CTextureCache* texCache)
    : m_mode(mode), m_lanePreview(lanePreview), m_texCache(texCache) {
    int prioAll = (mode == 2) ? 0x21 : 0x2a;
    int prioArr = (mode == 2) ? 0x1f : 0x28;
    kfc7::CreateMovieClip(m_mcAll, optionIfsHandle, "option_all", prioAll, false, false);
    kfc7::CreateMovieClip(m_mcArrow, optionIfsHandle, "arrow", prioArr, false, false);

    if (m_mcAll.ptr && m_mcArrow.ptr) {
        kfc7::SetVisible(m_mcAll.ptr, false);
        kfc7::SetVisible(m_mcArrow.ptr, false);
    }

    BuildPanels(mode, optionIfsHandle);

    kfc7::LogMsg("COptionSelect: mcAll=%p (rootH=%d, mcH=%d), mcArrow=%p, panels=%zu (gameMode=%u, subMode=%u, valk=%d, prem=%d, std=%d)",
                 m_mcAll.ptr, kfc7::GetMcRootHandle(m_mcAll.ptr), kfc7::GetMcHandle(m_mcAll.ptr),
                 m_mcArrow.ptr, m_panels.size(),
                 kfc7::GetGameMode(), kfc7::GetSubMode(),
                 kfc7::IsValkyrieModel() ? 1 : 0,
                 kfc7::IsPremiumTime() ? 1 : 0,
                 kfc7::IsOnlineStandard() ? 1 : 0);

    int savedId = kfc7::GetSavedCursorPanelId();
    for (size_t i = 0; i < m_panels.size(); ++i) {
        if (m_panels[i]->GetOptionId() == savedId) {
            m_selectedIndex = static_cast<int>(i);
            break;
        }
    }
    m_scrollPos = static_cast<float>(m_selectedIndex);
    LayoutPanels();
}

COptionSelect::~COptionSelect() {
    m_panels.clear();
    m_mcArrow.Reset();
    m_mcAll.Reset();
}

void COptionSelect::BuildPanels(int mode, void* optionIfsHandle) {
    m_panels.clear();
    auto add = [&](int optId) {
        m_panels.push_back(std::make_unique<COptionPanel>(optId, mode, optionIfsHandle));
    };

    uint32_t gameMode = kfc7::GetGameMode();
    uint32_t subMode = kfc7::GetSubMode();

    // Exact panel order and gating verified in KFC6 COptionSelect::ctor (0x1cc5b0..0x1cd308)
    add(2); // lane_speed
    add(3); // timing_sound
    add(4); // timing_graphs
    add(5); // early_late_style
    add(6); // ms_style
    add(7); // early_late_position

    if (kfc7::IsSCriticalMenuAllowed()) {
        add(16); // s_critical
    }

    if (m_lanePreview != nullptr) {
        add(8); // lane_preview
    }

    add(9); // system_voice

    if (kfc7::IsKonasuteLinkMenuAllowed()) {
        add(10); // link_konasute / link_usta
    }

    if (kfc7::IsValkyrieModel()) {
        add(11); // valkyrie_effect
    }

    add(17); // early_late_color
    add(12); // line_color_left
    add(13); // line_color_right
    add(18); // bg
    add(19); // rank

    if (kfc7::IsPremiumTime()) {
        add(20); // score_style
    }

    add(14); // random_mirror

    if (subMode != 3 && subMode != 7) {
        add(0); // rate_style
    }

    if (subMode != 3 && subMode != 7 && kfc7::IsArsAllowed()) {
        add(22); // rate_style_ars
    }

    add(1); // headphone_volume

    if (gameMode == 4) {
        add(15); // premium_challenge
    }

    if (subMode != 7) {
        add(21); // target
    }
}

void COptionSelect::Open() {
    if (m_state != State::Idle || m_panels.empty()) return;
    m_forceClose = false;
    m_scrollPos = static_cast<float>(m_selectedIndex);
    for (auto& p : m_panels) p->Refresh(true);
    m_state = State::In;
    kfc7::LogMsg("COptionSelect::Open (panels=%zu, selectedIdx=%d)", m_panels.size(), m_selectedIndex);
}

void COptionSelect::RequestForceClose() {
    m_forceClose = true;
}

const char* GetInfoSubClipName(int optionId) {
    switch (optionId) {
    case 1:  return "info_headphone_volume";
    case 2:  return "info_lane_speed";
    case 3:  return "info_timing_sound";
    case 4:  return "info_timing_graphs";
    case 5:  return "info_early_late_style";
    case 6:  return "info_ms_style";
    case 7:  return "info_early_late_position";
    case 8:  return "info_lane_preview";
    case 9:  return "info_system_voice";
    case 10: return kfc7::IsOptionFlag26() ? "info_link_usta" : "info_link_konasute";
    case 11: return "info_valkyrie_effect";
    case 12: return "info_line_color_left";
    case 13: return "info_line_color_right";
    case 14: return "info_random_mirror";
    case 16: return "info_s_critical";
    case 17: return "info_early_late_color";
    case 18: return "info_bg";
    case 19: return "info_rank";
    case 20: return "info_score_style";
    case 22: return "info_rate_style_ars";
    default: return nullptr;
    }
}

void COptionSelect::UpdateInfoAndHelp(int optionId) {
    if (!m_mcAll.ptr) return;

    // Match KFC6 CMCInformation::Update (0x1cb3c8..0x1cbbe4):
    // Most panels select a sub-clip on info_usr and swap "info_usr/info_usr";
    // options 0, 15, 21 swap directly onto "info_usr".
    const char* subClip = GetInfoSubClipName(optionId);
    const kfc7::GameSharedPtr* tex = m_texCache ? m_texCache->Get(optionId) : nullptr;
    if (subClip) {
        void* infoMc = kfc7::FindChildMC(m_mcAll.ptr, "info_usr");
        if (infoMc) {
            kfc7::SetChildMcSubClip(infoMc, subClip);
        }
        if (tex && tex->ptr) {
            kfc7::AfpSetTextureByPath(m_mcAll.ptr, "info_usr/info_usr", *tex);
        }
    } else {
        if (tex && tex->ptr) {
            kfc7::AfpSetTextureByPath(m_mcAll.ptr, "info_usr", *tex);
        }
    }

    // Update operation_usr frame label
    void* opMc = kfc7::FindChildMC(m_mcAll.ptr, "operation_usr");
    if (opMc) {
        const char* opLabel = "operation_01";
        if (optionId == 2) opLabel = "operation_02";
        else if (optionId == 8) opLabel = "operation_03";
        kfc7::AfpSetFrameLabel(kfc7::GetChildMcHandle(opMc), opLabel);
    }
}

void COptionSelect::LayoutPanels() {
    if (!m_mcAll.ptr || m_panels.empty()) return;

    // Smooth scroll interpolation (matches KFC6 0x1cd488: 0.25f lerp factor, snap < 0.001f)
    float target = static_cast<float>(m_selectedIndex);
    if (std::fabs(m_scrollPos - target) > 0.001f) {
        m_scrollPos += (target - m_scrollPos) * 0.25f;
    } else {
        m_scrollPos = target;
    }

    float baseX = 0.0f;
    float baseY = 0.0f;
    float scaleY = 1.0f;
    void* anchor = kfc7::FindChildMC(m_mcAll.ptr, "select_panel_usr");
    if (anchor) {
        int h = kfc7::GetChildMcHandle(anchor);
        kfc7::AfpGetPos(h, &baseX, &baseY);
        float scaleBuf[4]{ 1.0f, 1.0f, 1.0f, 1.0f };
        if (kfc7::AfpGetScale(h, scaleBuf)) {
            scaleY = scaleBuf[3]; // offset +0x3c in KFC6 0x1cd574
        }
    }

    // Panel horizontal spacing constant verified in KFC6 0x1cd597 -> 0x96208c (207.0f)
    constexpr float kPanelSpacing = 207.0f;
    for (size_t i = 0; i < m_panels.size(); ++i) {
        float offset = static_cast<float>(i) - m_scrollPos;
        float x = baseX + offset * kPanelSpacing;
        m_panels[i]->SetPosition(x, baseY);
        m_panels[i]->SetScale(scaleY, 1.0f, 1.0f);
        m_panels[i]->Update(static_cast<int>(i) == m_selectedIndex);
    }
}

void COptionSelect::ApplyOptionStep(int optionId, int delta) {
    if (delta == 0) return;

    int cur = kfc7::GetOptionValue(optionId);
    int next = cur;

    switch (optionId) {
    case 0: { // rate_style (EFFECTIVE, EXCESSIVE, [MAXXIVE])
        bool maxxiveAvail = kfc7::IsPremiumTime() && (kfc7::GetOptionValue(16) == 0);
        int count = maxxiveAvail ? 3 : 2;
        cur = kfc7::GetRateStyleEffective();
        next = (cur + delta) % count;
        if (next < 0) next += count;
        break;
    }
    case 1: // headphone_volume (1..10, clamp)
        next = cur + delta;
        if (next < 1) next = 1;
        if (next > 10) next = 10;
        break;
    case 2: // lane_speed (50..1000, step 1, clamp)
        next = cur + delta;
        if (next < 50) next = 50;
        if (next > 1000) next = 1000;
        break;
    case 3: // timing_sound
    case 4: { // timing_graphs
        bool isNew = (optionId == 4) ? kfc7::IsTimingVisualNew() : kfc7::IsTimingAudioNew();
        int lo = isNew ? -64 : -16;
        int hi = isNew ? 64 : 16;
        next = cur + delta;
        if (next < lo) next = lo;
        if (next > hi) next = hi;
        break;
    }
    case 8: // lane_preview (no value change)
        return;
    default: { // Wrap around [0 .. btnCount - 1]
        int count = m_panels[m_selectedIndex]->GetButtonCount();
        if (count <= 1) return;
        next = (cur + delta) % count;
        if (next < 0) next += count;
        break;
    }
    }

    if (next == cur) return;
    kfc7::SetOptionValue(optionId, next);

    // Sound effects matching KFC6 0x1ce1a4..0x1ce241
    if (optionId == 1) {
        // SetOptionValue(1) already plays headphone preview SE
    } else if (optionId >= 2 && optionId <= 4) {
        kfc7::PlaySE(10, 7);
    } else {
        kfc7::PlaySE(10, 4);
    }
}

void COptionSelect::HandleActiveInput() {
    if (m_panels.empty()) return;

    // Pause input while Lane Preview overlay is active
    if (m_lanePreview && kfc7::IsLanePreviewActive(m_lanePreview)) {
        return;
    }

    // Close on FX-L + FX-R or ForceClose
    if (m_forceClose || kfc7::IsFxLFxRPressed()) {
        m_state = State::Out;
        return;
    }

    // Left knob / panel navigation
    int nav = kfc7::GetTurntableDelta();
    if (nav != 0) {
        int count = static_cast<int>(m_panels.size());
        m_selectedIndex = (m_selectedIndex + nav) % count;
        if (m_selectedIndex < 0) m_selectedIndex += count;
        int optId = m_panels[m_selectedIndex]->GetOptionId();
        kfc7::PlaySE(10, 4);
        UpdateInfoAndHelp(optId);
        return;
    }

    int optId = m_panels[m_selectedIndex]->GetOptionId();

    // Start button (btn 3): opens Lane Preview on panel 8, closes menu elsewhere
    if (kfc7::IsButtonTrig(3)) {
        if (optId == 8 && m_lanePreview) {
            kfc7::OpenLanePreview(m_lanePreview);
        } else {
            m_state = State::Out;
        }
        return;
    }

    // Toggle favorite Hi-Speed on panel 2 via KFC7 option chord helper (0x223280(6))
    if (optId == 2 && kfc7::IsOptionChordTrig(6)) {
        kfc7::ToggleHiSpeedFavorite(kfc7::GetOptionValue(2));
        return;
    }

    // Right knob / value step
    int stepMode = 1; // +0x3b0 default (matches KFC6 0x1cdfdd)
    if (optId == 2) stepMode = 0; // +0x328 fine step for lane speed
    else if (optId == 1) stepMode = 2; // +0x438 coarse step for headphone volume
    int valDelta = kfc7::GetValueDelta(stepMode);
    if (valDelta != 0) {
        ApplyOptionStep(optId, valDelta);
    }
}

void COptionSelect::Update() {
    if (m_state == State::Idle) return;

    switch (m_state) {
    case State::In: {
        if (m_mcAll.ptr) {
            kfc7::AfpGotoAndPlayLoop(kfc7::GetMcHandle(m_mcAll.ptr), "in");
            kfc7::SetVisible(m_mcAll.ptr, true);
            SetAllChildrenVisible(m_mcAll.ptr, false);
        }
        if (m_mcArrow.ptr) {
            kfc7::AfpGotoAndPlayLoop(kfc7::GetMcHandle(m_mcArrow.ptr), "in");
            kfc7::SetVisible(m_mcArrow.ptr, true);
        }
        if (!m_panels.empty()) {
            UpdateInfoAndHelp(m_panels[m_selectedIndex]->GetOptionId());
        }
        for (auto& p : m_panels) {
            p->PlayIn();
        }
        kfc7::PlaySE(11, 5);
        m_state = State::WaitInEnd;
        break;
    }
    case State::WaitInEnd: {
        bool allDone = (!m_mcAll.ptr || kfc7::IsFrameLabelPast(m_mcAll.ptr, "in_end", 0)) &&
                       (!m_mcArrow.ptr || kfc7::IsFrameLabelPast(m_mcArrow.ptr, "in_end", 0));
        if (allDone) {
            kfc7::LogMsg("COptionSelect -> Active");
            for (const auto& p : m_panels) {
                if (p->GetOptionId() == 2) {
                    p->LogFontDebug();
                    break;
                }
            }
            m_state = State::Active;
        }
        break;
    }
    case State::Active:
        HandleActiveInput();
        break;
    case State::Out: {
        if (m_mcAll.ptr) kfc7::AfpGotoAndPlay(kfc7::GetMcHandle(m_mcAll.ptr), "out");
        if (m_mcArrow.ptr) kfc7::AfpGotoAndPlay(kfc7::GetMcHandle(m_mcArrow.ptr), "out");
        for (auto& p : m_panels) {
            p->PlayOut();
        }
        kfc7::PlaySE(12, 4);
        m_state = State::WaitOutEnd;
        break;
    }
    case State::WaitOutEnd: {
        bool allDone = (!m_mcAll.ptr || kfc7::IsFrameLabelPast(m_mcAll.ptr, "out_end", 0)) &&
                       (!m_mcArrow.ptr || kfc7::IsFrameLabelPast(m_mcArrow.ptr, "out_end", 0));
        if (allDone) {
            for (auto& p : m_panels) p->SetVisible(false);
            if (m_mcAll.ptr) kfc7::SetVisible(m_mcAll.ptr, false);
            if (m_mcArrow.ptr) kfc7::SetVisible(m_mcArrow.ptr, false);
            if (!m_panels.empty()) {
                kfc7::SetSavedCursorPanelId(m_panels[m_selectedIndex]->GetOptionId());
            }
            kfc7::LogMsg("COptionSelect -> Idle");
            m_state = State::Idle;
        }
        break;
    }
    default:
        break;
    }

    LayoutPanels();
}

void COptionSelect::Draw() {
    if (m_state == State::Idle) return;
    for (auto& p : m_panels) {
        p->DrawFont();
    }
}
