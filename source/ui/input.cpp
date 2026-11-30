#include "ui/input.hpp"

#include <cmath>
#include <cstring>
#include <vector>

#ifdef __3DS__
#include <3ds.h>
#endif

namespace moonsky {

#ifdef __3DS__
bool InputState::pressedA() const { return (down & KEY_A) != 0; }
bool InputState::pressedB() const { return (down & KEY_B) != 0; }
bool InputState::pressedX() const { return (down & KEY_X) != 0; }
bool InputState::pressedY() const { return (down & KEY_Y) != 0; }
bool InputState::pressedL() const { return (down & KEY_L) != 0; }
bool InputState::pressedR() const { return (down & KEY_R) != 0; }
bool InputState::pressedZL() const { return (down & KEY_ZL) != 0; }
bool InputState::pressedZR() const { return (down & KEY_ZR) != 0; }
bool InputState::pressedStart() const { return (down & KEY_START) != 0; }
bool InputState::pressedSelect() const { return (down & KEY_SELECT) != 0; }
bool InputState::pressedUp() const { return (down & KEY_DUP) != 0; }
bool InputState::pressedDown() const { return (down & KEY_DDOWN) != 0; }
bool InputState::pressedLeft() const { return (down & KEY_DLEFT) != 0; }
bool InputState::pressedRight() const { return (down & KEY_DRIGHT) != 0; }
bool InputState::heldUp() const { return (held & KEY_DUP) != 0; }
bool InputState::heldDown() const { return (held & KEY_DDOWN) != 0; }
bool InputState::heldLeft() const { return (held & KEY_DLEFT) != 0; }
bool InputState::heldRight() const { return (held & KEY_DRIGHT) != 0; }
#else
bool InputState::pressedA() const { return false; }
bool InputState::pressedB() const { return false; }
bool InputState::pressedX() const { return false; }
bool InputState::pressedY() const { return false; }
bool InputState::pressedL() const { return false; }
bool InputState::pressedR() const { return false; }
bool InputState::pressedZL() const { return false; }
bool InputState::pressedZR() const { return false; }
bool InputState::pressedStart() const { return false; }
bool InputState::pressedSelect() const { return false; }
bool InputState::pressedUp() const { return false; }
bool InputState::pressedDown() const { return false; }
bool InputState::pressedLeft() const { return false; }
bool InputState::pressedRight() const { return false; }
bool InputState::heldUp() const { return false; }
bool InputState::heldDown() const { return false; }
bool InputState::heldLeft() const { return false; }
bool InputState::heldRight() const { return false; }
#endif

void InputManager::update(float dt) {
    state_.tapped = false;
    state_.longPressed = false;
    state_.navUp = state_.navDown = state_.navLeft = state_.navRight = false;

#ifdef __3DS__
    hidScanInput();
    state_.down = hidKeysDown();
    state_.held = hidKeysHeld();
    state_.up = hidKeysUp();

    // Left Stick (Circle Pad) -> smooth bottom-screen scrolling
    circlePosition cpad{};
    hidCircleRead(&cpad);
    auto normStick = [](s16 v, float deadzone) -> float {
        float f = static_cast<float>(v) / 156.0f;
        if (std::fabs(f) < deadzone) return 0.0f;
        float mag = (std::fabs(f) - deadzone) / (1.0f - deadzone);
        if (mag > 1.0f) mag = 1.0f;
        return f < 0.0f ? -mag : mag;
    };
    state_.cpadX = normStick(cpad.dx, 0.18f);
    state_.cpadY = normStick(cpad.dy, 0.18f);

    // C-Stick (New 3DS right nub) -> smooth top-screen scrolling & lightbox panning
    circlePosition cstick{};
    hidCstickRead(&cstick);
    state_.cstickX = normStick(cstick.dx, 0.16f);
    state_.cstickY = normStick(cstick.dy, 0.16f);

    // Touchscreen
    touchPosition tp{};
    hidTouchRead(&tp);
    bool touching = (state_.held & KEY_TOUCH) != 0;
    state_.touchDown = touching && !wasTouching_;
    state_.touchHeld = touching;
    state_.touchUp = !touching && wasTouching_;

    if (state_.touchDown) {
        state_.touchX = static_cast<float>(tp.px);
        state_.touchY = static_cast<float>(tp.py);
        state_.touchStartX = state_.touchX;
        state_.touchStartY = state_.touchY;
        touchHoldSec_ = 0.0f;
        dragged_ = false;
        longPressFired_ = false;
    } else if (touching) {
        state_.touchX = static_cast<float>(tp.px);
        state_.touchY = static_cast<float>(tp.py);
        touchHoldSec_ += dt;
        float dx = state_.touchX - state_.touchStartX;
        float dy = state_.touchY - state_.touchStartY;
        if (dx * dx + dy * dy > 81.0f) { // > 9px drag threshold
            dragged_ = true;
        }
        if (!dragged_ && !longPressFired_ && touchHoldSec_ >= 0.55f) {
            state_.longPressed = true;
            state_.tapX = state_.touchX;
            state_.tapY = state_.touchY;
            longPressFired_ = true;
        }
    } else if (state_.touchUp) {
        if (!dragged_ && !longPressFired_) {
            state_.tapped = true;
            state_.tapX = state_.touchStartX;
            state_.tapY = state_.touchStartY;
        }
    }
    wasTouching_ = touching;

    // Smooth auto-repeat for D-Pad / Circle Pad navigation
    bool dirsDown[4] = {state_.pressedUp(), state_.pressedDown(), state_.pressedLeft(), state_.pressedRight()};
    bool dirsHeld[4] = {state_.heldUp(), state_.heldDown(), state_.heldLeft(), state_.heldRight()};
    bool* dirsOut[4] = {&state_.navUp, &state_.navDown, &state_.navLeft, &state_.navRight};

    for (int i = 0; i < 4; ++i) {
        if (dirsDown[i]) {
            *dirsOut[i] = true;
            repeatTimer_[i] = 0.34f;
        } else if (dirsHeld[i]) {
            repeatTimer_[i] -= dt;
            if (repeatTimer_[i] <= 0.0f) {
                *dirsOut[i] = true;
                repeatTimer_[i] = 0.09f;
            }
        } else {
            repeatTimer_[i] = 0.0f;
        }
    }
#else
    (void)dt;
#endif
}

bool InputManager::promptText(const std::string& hint,
                              std::string& inOutText,
                              size_t maxLen,
                              bool multiline,
                              bool password) {
#ifdef __3DS__
    SwkbdState swkbd;
    size_t bufSize = maxLen * 4 + 16;
    std::vector<char> buf(bufSize, 0);

    swkbdInit(&swkbd, SWKBD_TYPE_NORMAL, 2, static_cast<int>(maxLen));
    swkbdSetHintText(&swkbd, hint.c_str());
    if (!inOutText.empty()) {
        swkbdSetInitialText(&swkbd, inOutText.c_str());
    }
    swkbdSetButton(&swkbd, SWKBD_BUTTON_LEFT, "Cancel", false);
    swkbdSetButton(&swkbd, SWKBD_BUTTON_RIGHT, "Confirm", true);

    u32 feats = SWKBD_ALLOW_HOME | SWKBD_ALLOW_RESET | SWKBD_ALLOW_POWER | SWKBD_PREDICTIVE_INPUT;
    if (multiline) feats |= SWKBD_MULTILINE;
    swkbdSetFeatures(&swkbd, feats);

    if (password) {
        swkbdSetPasswordMode(&swkbd, SWKBD_PASSWORD_HIDE_DELAY);
    }

    SwkbdButton btn = swkbdInputText(&swkbd, buf.data(), buf.size());
    // Consume any lingering touch/button state from closing the keyboard
    hidScanInput();
    if (btn == SWKBD_BUTTON_CONFIRM) {
        inOutText = std::string(buf.data());
        return true;
    }
    return false;
#else
    (void)hint;
    (void)inOutText;
    (void)maxLen;
    (void)multiline;
    (void)password;
    return false;
#endif
}

} // namespace moonsky
