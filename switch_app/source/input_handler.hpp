#pragma once

#include <switch.h>

namespace xmb {

struct InputState {
    bool left = false;
    bool right = false;
    bool up = false;
    bool down = false;
    bool confirm = false;    // A
    bool back = false;       // B
    bool refresh = false;    // X
    bool search = false;     // Y
    bool pageUp = false;     // L
    bool pageDown = false;   // R
    bool filterPrev = false;  // ZL
    bool filterNext = false;  // ZR
    bool toggleSelect = false;// - (Minus) batch select
    bool cycleSort = false;   // R3 (StickR)
    bool exitApp = false;     // + (Plus)
    bool touchTap = false;    // Touch screen tap
};

class InputHandler {
public:
    void Init();
    InputState Poll(float dtSeconds);

private:
    PadState pad_{};
    float holdTimerX_ = 0.0f;
    float holdTimerY_ = 0.0f;
    int lastDirX_ = 0;
    int lastDirY_ = 0;
    bool wasTouched_ = false;
};

} // namespace xmb
