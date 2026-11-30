#include "ui/m3e_motion.hpp"
#include "ui/m3e_theme.hpp"

#include <algorithm>
#include <cmath>

namespace moonsky {

namespace {
MotionScheme gMotionScheme = MotionScheme::Expressive;
}

void M3EMotion::setScheme(MotionScheme s) {
    gMotionScheme = s;
}

MotionScheme M3EMotion::scheme() {
    return gMotionScheme;
}

std::string M3EMotion::schemeName(MotionScheme s) {
    switch (s) {
        case MotionScheme::Expressive: return "Expressive Spring";
        case MotionScheme::Standard: return "Standard";
        case MotionScheme::Reduced: return "Reduced Motion";
    }
    return "Expressive Spring";
}

SpringSpec M3EMotion::specFor(SpringToken token) {
    if (gMotionScheme == MotionScheme::Reduced) {
        return SpringSpec{4000.0f, 1.0f};
    }

    if (gMotionScheme == MotionScheme::Expressive) {
        switch (token) {
            case SpringToken::SpatialFast:    return SpringSpec{800.0f, 0.60f};
            case SpringToken::SpatialDefault: return SpringSpec{380.0f, 0.72f};
            case SpringToken::SpatialSlow:    return SpringSpec{200.0f, 0.80f};
            case SpringToken::EffectsFast:    return SpringSpec{3800.0f, 1.00f};
            case SpringToken::EffectsDefault: return SpringSpec{1600.0f, 1.00f};
            case SpringToken::EffectsSlow:    return SpringSpec{800.0f, 1.00f};
        }
    } else {
        // Standard scheme: minimal overshoot
        switch (token) {
            case SpringToken::SpatialFast:    return SpringSpec{1400.0f, 0.90f};
            case SpringToken::SpatialDefault: return SpringSpec{700.0f, 0.90f};
            case SpringToken::SpatialSlow:    return SpringSpec{300.0f, 0.90f};
            case SpringToken::EffectsFast:    return SpringSpec{3800.0f, 1.00f};
            case SpringToken::EffectsDefault: return SpringSpec{1600.0f, 1.00f};
            case SpringToken::EffectsSlow:    return SpringSpec{800.0f, 1.00f};
        }
    }
    return SpringSpec{380.0f, 0.75f};
}

float SpringValue::update(float dt) {
    if (dt <= 0.0f) return value_;
    if (dt > 0.05f) dt = 0.05f;

    if (M3EMotion::scheme() == MotionScheme::Reduced) {
        value_ = target_;
        velocity_ = 0.0f;
        return value_;
    }

    SpringSpec spec = M3EMotion::specFor(token_);
    const float k = spec.stiffness;
    const float c = 2.0f * spec.dampingRatio * std::sqrt(k);

    // Sub-step integration (4 sub-steps per frame) guarantees unconditional stability for high stiffness
    constexpr int kSubSteps = 4;
    float h = dt / static_cast<float>(kSubSteps);
    for (int i = 0; i < kSubSteps; ++i) {
        float disp = value_ - target_;
        float accel = -k * disp - c * velocity_;
        velocity_ += accel * h;
        value_ += velocity_ * h;
    }

    if (settled()) {
        value_ = target_;
        velocity_ = 0.0f;
    }
    return value_;
}

bool SpringValue::settled() const {
    return std::fabs(value_ - target_) < 0.001f && std::fabs(velocity_) < 0.005f;
}

// =========================================================================
// SpringColor
// =========================================================================

SpringColor::SpringColor(uint32_t initial)
    : r_(static_cast<float>(initial & 0xFF), SpringToken::EffectsDefault),
      g_(static_cast<float>((initial >> 8) & 0xFF), SpringToken::EffectsDefault),
      b_(static_cast<float>((initial >> 16) & 0xFF), SpringToken::EffectsDefault),
      a_(static_cast<float>((initial >> 24) & 0xFF), SpringToken::EffectsDefault) {}

void SpringColor::setTarget(uint32_t rgba) {
    r_.setTarget(static_cast<float>(rgba & 0xFF));
    g_.setTarget(static_cast<float>((rgba >> 8) & 0xFF));
    b_.setTarget(static_cast<float>((rgba >> 16) & 0xFF));
    a_.setTarget(static_cast<float>((rgba >> 24) & 0xFF));
}

void SpringColor::snap(uint32_t rgba) {
    r_.snap(static_cast<float>(rgba & 0xFF));
    g_.snap(static_cast<float>((rgba >> 8) & 0xFF));
    b_.snap(static_cast<float>((rgba >> 16) & 0xFF));
    a_.snap(static_cast<float>((rgba >> 24) & 0xFF));
}

uint32_t SpringColor::update(float dt) {
    r_.update(dt);
    g_.update(dt);
    b_.update(dt);
    a_.update(dt);
    return value();
}

uint32_t SpringColor::value() const {
    auto cl = [](float v) -> uint8_t {
        if (v < 0.0f) return 0;
        if (v > 255.0f) return 255;
        return static_cast<uint8_t>(std::round(v));
    };
    return rgba32(cl(r_.value()), cl(g_.value()), cl(b_.value()), cl(a_.value()));
}

// =========================================================================
// KineticScroller
// =========================================================================

void KineticScroller::setBounds(float contentHeight, float viewportHeight) {
    contentHeight_ = contentHeight;
    viewportHeight_ = viewportHeight;
    maxScroll_ = std::max(0.0f, contentHeight_ - viewportHeight_);
    if (!dragging_ && offset_ > maxScroll_ && !useTarget_) {
        targetOffset_ = maxScroll_;
        useTarget_ = true;
    }
}

void KineticScroller::beginDrag(float pointerY) {
    dragging_ = true;
    useTarget_ = false;
    velocity_ = 0.0f;
    lastPointerY_ = pointerY;
}

void KineticScroller::updateDrag(float pointerY, float dt) {
    if (!dragging_) return;
    float dy = lastPointerY_ - pointerY;
    lastPointerY_ = pointerY;

    // Rubber-band resistance when overscrolling past top or bottom
    if (offset_ < 0.0f || offset_ > maxScroll_) {
        dy *= 0.42f;
    }
    offset_ += dy;
    if (dt > 0.0001f) {
        float instVel = dy / dt;
        velocity_ = velocity_ * 0.65f + instVel * 0.35f;
    }
}

void KineticScroller::endDrag() {
    if (!dragging_) return;
    dragging_ = false;
    if (offset_ < -38.0f) {
        pullTriggered_ = true;
    }
    if (offset_ < 0.0f) {
        targetOffset_ = 0.0f;
        useTarget_ = true;
        velocity_ = 0.0f;
    } else if (offset_ > maxScroll_) {
        targetOffset_ = maxScroll_;
        useTarget_ = true;
        velocity_ = 0.0f;
    }
}

void KineticScroller::scrollBy(float delta) {
    useTarget_ = true;
    if (targetOffset_ < 0.0f) targetOffset_ = 0.0f;
    targetOffset_ = std::max(0.0f, std::min(maxScroll_, targetOffset_ + delta));
}

void KineticScroller::scrollTo(float y, bool immediate) {
    y = std::max(0.0f, std::min(maxScroll_, y));
    targetOffset_ = y;
    if (immediate) {
        offset_ = y;
        velocity_ = 0.0f;
        useTarget_ = false;
    } else {
        useTarget_ = true;
    }
}

void KineticScroller::ensureVisible(float itemTop, float itemBottom, float padding) {
    float viewTop = useTarget_ ? targetOffset_ : offset_;
    float viewBot = viewTop + viewportHeight_;
    if (itemTop - padding < viewTop) {
        scrollTo(itemTop - padding, false);
    } else if (itemBottom + padding > viewBot) {
        scrollTo(itemBottom + padding - viewportHeight_, false);
    }
}

void KineticScroller::update(float dt) {
    if (dt <= 0.0f) return;
    if (dt > 0.05f) dt = 0.05f;
    if (dragging_) return;

    if (useTarget_) {
        SpringSpec spec = M3EMotion::specFor(SpringToken::SpatialDefault);
        float k = spec.stiffness;
        float c = 2.0f * std::max(0.85f, spec.dampingRatio) * std::sqrt(k);
        constexpr int kSteps = 4;
        float h = dt / kSteps;
        for (int i = 0; i < kSteps; ++i) {
            float accel = -k * (offset_ - targetOffset_) - c * velocity_;
            velocity_ += accel * h;
            offset_ += velocity_ * h;
        }
        if (std::fabs(offset_ - targetOffset_) < 0.25f && std::fabs(velocity_) < 1.0f) {
            offset_ = targetOffset_;
            velocity_ = 0.0f;
            useTarget_ = false;
        }
        return;
    }

    // Free fling deceleration
    if (std::fabs(velocity_) > 1.0f) {
        offset_ += velocity_ * dt;
        float decay = std::exp(-5.5f * dt);
        velocity_ *= decay;
    } else {
        velocity_ = 0.0f;
    }

    // Elastic rubber-band bounce back when outside bounds
    if (offset_ < 0.0f) {
        targetOffset_ = 0.0f;
        useTarget_ = true;
    } else if (offset_ > maxScroll_) {
        targetOffset_ = maxScroll_;
        useTarget_ = true;
    }
}

// =========================================================================
// RippleEffect
// =========================================================================

void RippleEffect::trigger(float cx, float cy, float radius) {
    x = cx;
    y = cy;
    maxRadius = radius;
    progress = 0.0f;
    alpha = 0.28f;
    active = true;
}

void RippleEffect::update(float dt) {
    if (!active) return;
    progress += dt * 3.4f;
    if (progress >= 1.0f) {
        progress = 1.0f;
        alpha -= dt * 1.4f;
        if (alpha <= 0.0f) {
            alpha = 0.0f;
            active = false;
        }
    } else {
        alpha = 0.28f * (1.0f - progress * 0.45f);
    }
}

// =========================================================================
// MorphingLoaderState
// =========================================================================

void MorphingLoaderState::update(float dt) {
    phase += dt * 1.65f;
    rotation += dt * 2.4f;
    if (phase >= 1.0f) {
        phase -= 1.0f;
        shapeIndex = (shapeIndex + 1) % 4;
        morphSpring.snap(0.0f);
        morphSpring.setTarget(1.0f);
    }
    morphSpring.update(dt);
}

} // namespace moonsky
