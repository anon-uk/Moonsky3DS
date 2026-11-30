#pragma once

#include <cstdint>
#include <string>

namespace moonsky {

struct InputState {
    uint32_t down = 0;
    uint32_t held = 0;
    uint32_t up = 0;

    // Touch state (Bottom screen 320x240)
    bool touchDown = false;
    bool touchHeld = false;
    bool touchUp = false;
    bool tapped = false;     // Clean tap (minimal drag distance)
    bool longPressed = false;
    float touchX = 0.0f;
    float touchY = 0.0f;
    float touchStartX = 0.0f;
    float touchStartY = 0.0f;
    float tapX = 0.0f;
    float tapY = 0.0f;

    // Left Stick (Circle Pad) -> smooth bottom-screen scrolling (-1.0 .. +1.0)
    float cpadX = 0.0f;
    float cpadY = 0.0f;

    // C-Stick (New 3DS right nub) -> smooth top-screen scrolling & lightbox panning (-1.0 .. +1.0)
    float cstickX = 0.0f;
    float cstickY = 0.0f;

    // Key helpers (cross-platform abstractions over libctru KEY_*)
    bool pressedA() const;
    bool pressedB() const;
    bool pressedX() const;
    bool pressedY() const;
    bool pressedL() const;
    bool pressedR() const;
    bool pressedZL() const;
    bool pressedZR() const;
    bool pressedStart() const;
    bool pressedSelect() const;
    bool pressedUp() const;
    bool pressedDown() const;
    bool pressedLeft() const;
    bool pressedRight() const;
    bool heldUp() const;
    bool heldDown() const;
    bool heldLeft() const;
    bool heldRight() const;

    // Auto-repeating directional triggers (D-Pad only; Left Stick is for smooth scrolling)
    bool navUp = false;
    bool navDown = false;
    bool navLeft = false;
    bool navRight = false;
};

class InputManager {
public:
    void update(float dt);
    const InputState& state() const { return state_; }

    // Open Nintendo 3DS native software keyboard (swkbd)
    static bool promptText(const std::string& hint,
                           std::string& inOutText,
                           size_t maxLen = 300,
                           bool multiline = false,
                           bool password = false);

private:
    InputState state_{};
    bool wasTouching_ = false;
    float touchHoldSec_ = 0.0f;
    bool dragged_ = false;
    bool longPressFired_ = false;
    float repeatTimer_[4] = {0.0f, 0.0f, 0.0f, 0.0f};
};

} // namespace moonsky
