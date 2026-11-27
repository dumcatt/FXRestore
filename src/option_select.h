#pragma once
#include "kfc7_api.h"
#include "option_panel.h"
#include <memory>
#include <unordered_map>
#include <vector>

class CTextureCache {
public:
    void PreloadAll();
    void Clear();
    const kfc7::GameSharedPtr* Get(int optionId) const;

private:
    std::unordered_map<int, kfc7::GameSharedPtr> m_textures;
};

class COptionSelect {
public:
    enum class State {
        Idle = 0,
        In = 1,
        WaitInEnd = 2,
        Active = 3,
        Out = 4,
        WaitOutEnd = 5,
    };

    COptionSelect(int mode, void* lanePreview, void* optionIfsHandle, CTextureCache* texCache);
    ~COptionSelect();

    COptionSelect(const COptionSelect&) = delete;
    COptionSelect& operator=(const COptionSelect&) = delete;

    void Open();
    void RequestForceClose();
    void Update();
    void Draw();

    bool IsIdle() const { return m_state == State::Idle; }
    bool IsOpen() const { return m_state != State::Idle; }

private:
    void BuildPanels(int mode, void* optionIfsHandle);
    void UpdateInfoAndHelp(int optionId);
    void LayoutPanels();
    void HandleActiveInput();
    void ApplyOptionStep(int optionId, int delta);

    State m_state = State::Idle;
    int m_mode = 0;
    int m_selectedIndex = 0;
    float m_scrollPos = 0.0f;
    bool m_forceClose = false;

    void* m_lanePreview = nullptr;
    CTextureCache* m_texCache = nullptr;

    kfc7::GameSharedPtr m_mcAll{};
    kfc7::GameSharedPtr m_mcArrow{};
    std::vector<std::unique_ptr<COptionPanel>> m_panels;
};
