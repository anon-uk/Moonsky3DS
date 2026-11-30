#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace moonsky {

enum class MotionScheme {
    Expressive = 0, // M3E default: energetic spatial springs with lively overshoot
    Standard = 1,   // Higher damping, subtle functional motion
    Reduced = 2     // Instant/minimal motion for accessibility
};

enum class SpringToken {
    SpatialFast,    // Buttons, pill indicators, like heart bounce, FAB morph
    SpatialDefault, // Sheets, screen transitions, card expand
    SpatialSlow,    // Hero entrance, login artwork
    EffectsFast,    // Hover/press tint, scrim flash (damping=1.0, never overshoots)
    EffectsDefault, // Opacity fades, color transitions (damping=1.0)
    EffectsSlow     // Theme crossfade (damping=1.0)
};

struct SpringSpec {
    float stiffness = 380.0f;
    float dampingRatio = 0.72f;
};

class M3EMotion {
public:
    static void setScheme(MotionScheme s);
    static MotionScheme scheme();
    static SpringSpec specFor(SpringToken token);
    static std::string schemeName(MotionScheme s);
};

// Physics-driven M3 Expressive damped harmonic oscillator spring
class SpringValue {
public:
    explicit SpringValue(float initial = 0.0f, SpringToken token = SpringToken::SpatialDefault)
        : value_(initial), target_(initial), velocity_(0.0f), token_(token) {}

    void setToken(SpringToken t) { token_ = t; }
    void setTarget(float t) { target_ = t; }
    void snap(float v) { value_ = target_ = v; velocity_ = 0.0f; }
    void impulse(float dv) { velocity_ += dv; }

    float update(float dt);

    float value() const { return value_; }
    float target() const { return target_; }
    float velocity() const { return velocity_; }
    bool settled() const;

private:
    float value_ = 0.0f;
    float target_ = 0.0f;
    float velocity_ = 0.0f;
    SpringToken token_ = SpringToken::SpatialDefault;
};

// Critically damped RGBA color spring (uses Effects token so color never overshoots)
class SpringColor {
public:
    explicit SpringColor(uint32_t initial = 0);

    void setTarget(uint32_t rgba);
    void snap(uint32_t rgba);
    uint32_t update(float dt);
    uint32_t value() const;

private:
    SpringValue r_, g_, b_, a_;
};

// M3E kinetic scroller with rubber-band overscroll & pull-to-refresh spring
class KineticScroller {
public:
    void setBounds(float contentHeight, float viewportHeight);
    void beginDrag(float pointerY);
    void updateDrag(float pointerY, float dt);
    void endDrag();
    void scrollBy(float delta);
    void scrollTo(float y, bool immediate = false);
    void ensureVisible(float itemTop, float itemBottom, float padding = 12.0f);
    void update(float dt);

    float offset() const { return offset_; }
    float maxScroll() const { return maxScroll_; }
    float pullDistance() const { return offset_ < 0.0f ? -offset_ : 0.0f; }
    bool pullTriggered() const { return pullTriggered_; }
    void consumePullTrigger() { pullTriggered_ = false; }
    bool isDragging() const { return dragging_; }

private:
    float offset_ = 0.0f;
    float targetOffset_ = 0.0f;
    float velocity_ = 0.0f;
    float contentHeight_ = 0.0f;
    float viewportHeight_ = 200.0f;
    float maxScroll_ = 0.0f;

    bool dragging_ = false;
    bool useTarget_ = false;
    bool pullTriggered_ = false;
    float lastPointerY_ = 0.0f;
};

// Expanding Material 3 touch ripple
struct RippleEffect {
    float x = 0.0f;
    float y = 0.0f;
    float maxRadius = 60.0f;
    float progress = 0.0f;
    float alpha = 0.0f;
    bool active = false;

    void trigger(float cx, float cy, float radius);
    void update(float dt);
};

// Material 3 Expressive morphing polygon loading indicator state
struct MorphingLoaderState {
    float phase = 0.0f;      // Continuous phase
    float rotation = 0.0f;   // Rotation radians
    int shapeIndex = 0;      // Cycles through 4 expressive shapes (clover, scalloped, squircle, burst)
    SpringValue morphSpring{0.0f, SpringToken::SpatialFast};

    void update(float dt);
};

} // namespace moonsky
