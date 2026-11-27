#pragma once
#include "kfc7_api.h"
#include <cstdint>
#include <vector>

class COptionPanel {
public:
    COptionPanel(int optionId, int mode, void* optionIfsHandle);
    ~COptionPanel();

    COptionPanel(const COptionPanel&) = delete;
    COptionPanel& operator=(const COptionPanel&) = delete;

    int GetOptionId() const { return m_optionId; }
    void* GetMovieClip() const { return m_mc.ptr; }

    void SetVisible(bool visible);
    void SetFrameLabel(const char* label);
    void PlayIn();
    void PlayOut();
    void SetPosition(float x, float y);
    void SetScale(float sx, float sy, float sz);

    void Update(bool isSelected);
    void Refresh(bool force = false);
    void DrawFont();
    void LogFontDebug() const;

    int GetButtonCount() const { return static_cast<int>(m_buttons.size()); }

private:
    void SetSelectedButton(int btnIdx);
    void SetButtonOn(int btnIdx);
    void SetEarlyLateColorTitle(bool isOn);
    void UpdateBarAndFont(int value);

    int m_optionId = 0;
    int m_cachedValue = -1000000;
    int m_barMin = 0;
    int m_barMax = 0;
    bool m_hasFont = false;
    bool m_isSelected = false;

    kfc7::GameSharedPtr m_mc{};
    kfc7::KazariFontBuffer m_font{};
    std::vector<const char*> m_buttons;
};
