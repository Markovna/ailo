#include "OrbitCameraPlugin.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include <glm/gtc/constants.hpp>
#include <glm/gtc/quaternion.hpp>

#include "app/App.h"
#include "ecs/CameraController.h"
#include "ecs/Hierarchy.h"
#include "input/InputSystem.h"

namespace ailo {

glm::vec3 OrbitCamera::position() const {
    return target + distance * glm::vec3(
        std::cos(pitch) * std::cos(yaw),
        std::sin(pitch),
        std::cos(pitch) * std::sin(yaw));
}

namespace {

enum class DragMode { None, Rotate, Pan, Look };

// Input gathered by the event callbacks since the last update; applied to the orbit cameras by the controller.
struct OrbitCameraInput {
    DragMode mode = DragMode::None;
    double lastX = 0.0;
    double lastY = 0.0;

    glm::vec2 rotateDelta { 0.0f };
    glm::vec2 touchRotateDelta { 0.0f };
    glm::vec2 panDelta { 0.0f };
    glm::vec2 lookDelta { 0.0f };
    float scroll = 0.0f;
    float flyScroll = 0.0f;
    // Distance multiplier from pinching.
    float pinch = 1.0f;

    // Touches that drive the camera: the ones that didn't start on ImGui.
    std::vector<uint32_t> touches;
};

void subscribeInput(InputSystem& input, const InputCapture& capture, OrbitCameraInput& state) {
    input.subscribe<MouseButtonPressedEvent>([&input, &capture, &state](const MouseButtonPressedEvent& e) {
        if (state.mode != DragMode::None || capture.mouse) {
            return;
        }
        if (e.button == MouseButton::Left && input.isKeyPressed(KeyCode::LeftAlt)) {
            state.mode = input.isKeyPressed(KeyCode::LeftControl) ? DragMode::Pan : DragMode::Rotate;
        } else if (e.button == MouseButton::Right) {
            state.mode = DragMode::Look;
        } else {
            return;
        }
        state.lastX = e.x;
        state.lastY = e.y;
    });

    input.subscribe<MouseButtonReleasedEvent>([&state](const MouseButtonReleasedEvent& e) {
        const MouseButton held = state.mode == DragMode::Look ? MouseButton::Right : MouseButton::Left;
        if (state.mode != DragMode::None && e.button == held) {
            state.mode = DragMode::None;
        }
    });

    input.subscribe<MouseMovedEvent>([&state](const MouseMovedEvent& e) {
        if (state.mode == DragMode::None) {
            return;
        }

        const glm::vec2 delta(static_cast<float>(e.x - state.lastX), static_cast<float>(e.y - state.lastY));
        state.lastX = e.x;
        state.lastY = e.y;

        switch (state.mode) {
            case DragMode::Rotate: state.rotateDelta += delta; break;
            case DragMode::Pan: state.panDelta += delta; break;
            case DragMode::Look: state.lookDelta += delta; break;
            case DragMode::None: break;
        }
    });

    input.subscribe<MouseScrolledEvent>([&capture, &state](const MouseScrolledEvent& e) {
        if (capture.mouse) {
            return;
        }
        (state.mode == DragMode::Look ? state.flyScroll : state.scroll) += static_cast<float>(e.yOffset);
    });
}

// Runs in the update, after ImGui's NewFrame has seen this frame's presses, so InputCapture::mouse tells whether a new
// touch landed on UI. Subscribing to the press event would only see the previous frame's capture, and a finger
// doesn't hover before it touches.
void gatherTouches(OrbitCameraInput& state, const InputSystem& input, const InputCapture& capture) {
    for (const Touch& t : input.touches()) {
        if (t.pressedThisFrame && !t.releasedThisFrame && !capture.mouse &&
            !std::ranges::contains(state.touches, t.id)) {
            state.touches.push_back(t.id);
        }
    }

    std::vector<const Touch*> active;
    for (uint32_t id : state.touches) {
        const Touch* t = input.touch(id);
        if (t && !t->canceled) {
            active.push_back(t);
        }
    }

    if (active.size() == 1) {
        state.touchRotateDelta += glm::vec2(active[0]->deltaX, active[0]->deltaY);
    } else if (active.size() >= 2) {
        const glm::vec2 a(active[0]->x, active[0]->y);
        const glm::vec2 b(active[1]->x, active[1]->y);
        const glm::vec2 prevA = a - glm::vec2(active[0]->deltaX, active[0]->deltaY);
        const glm::vec2 prevB = b - glm::vec2(active[1]->deltaX, active[1]->deltaY);

        state.panDelta += (a + b - prevA - prevB) * 0.5f;
        const float span = glm::distance(a, b);
        const float prevSpan = glm::distance(prevA, prevB);
        if (span > 1.0f && prevSpan > 1.0f) {
            state.pinch *= prevSpan / span;
        }
    }

    std::erase_if(state.touches, [&input](uint32_t id) {
        const Touch* t = input.touch(id);
        return !t || t->releasedThisFrame;
    });
}

void rotate(OrbitCamera& orbit, glm::vec2 delta) {
    orbit.yaw += delta.x * orbit.rotateSpeed;
    // Clamp pitch to avoid flipping over the poles
    orbit.pitch = glm::clamp(orbit.pitch + delta.y * orbit.rotateSpeed,
        -glm::half_pi<float>() + 0.1f, glm::half_pi<float>() - 0.1f);
}

// Camera-relative movement direction from WASD/QE, not normalized.
glm::vec3 flyDirection(const InputSystem& input) {
    auto axis = [&input](KeyCode positive, KeyCode negative) {
        return (input.isKeyPressed(positive) ? 1.0f : 0.0f) - (input.isKeyPressed(negative) ? 1.0f : 0.0f);
    };
    return { axis(KeyCode::D, KeyCode::A), axis(KeyCode::E, KeyCode::Q), axis(KeyCode::W, KeyCode::S) };
}

// Looks around the camera position: the target moves, not the camera.
void applyLook(OrbitCamera& orbit, const OrbitCameraInput& input) {
    orbit.flySpeed = glm::clamp(orbit.flySpeed * std::pow(orbit.flySpeedStep, input.flyScroll),
        orbit.minFlySpeed, orbit.maxFlySpeed);

    const glm::vec3 position = orbit.position();
    rotate(orbit, input.lookDelta);
    orbit.target = position + glm::normalize(orbit.target - orbit.position()) * orbit.distance;
}

// Moves the camera and its target by the camera-relative move.
void applyMove(OrbitCamera& orbit, glm::vec3 move, bool fast, float dt) {
    glm::vec3 forward = glm::normalize(orbit.target - orbit.position());
    glm::vec3 right = glm::normalize(glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f)));
    glm::vec3 up = glm::cross(right, forward);

    float speed = orbit.flySpeed * (fast ? orbit.flyFastMultiplier : 1.0f) * dt;
    orbit.target += glm::normalize(right * move.x + up * move.y + forward * move.z) * speed;
}

void applyInput(OrbitCamera& orbit, const OrbitCameraInput& input) {
    rotate(orbit, input.rotateDelta);
    rotate(orbit, input.touchRotateDelta * (orbit.touchRotateSpeed / orbit.rotateSpeed));

    if (input.panDelta != glm::vec2(0.0f)) {
        glm::vec3 forward = glm::normalize(orbit.target - orbit.position());
        glm::vec3 right = glm::normalize(glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f)));
        glm::vec3 up = glm::normalize(glm::cross(right, forward));

        float panSpeed = orbit.distance * orbit.panSpeed;
        orbit.target -= right * input.panDelta.x * panSpeed;
        orbit.target += up * input.panDelta.y * panSpeed;
    }

    orbit.distance = glm::clamp((orbit.distance - input.scroll * orbit.zoomSpeed) * input.pinch,
        orbit.minDistance, orbit.maxDistance);
}

class OrbitCameraController final : public CameraController {
public:
    OrbitCameraController(Scene& scene, OrbitCameraInput& input, const InputSystem& keys, const InputCapture& capture)
        : m_scene(scene), m_input(input), m_keys(keys), m_capture(capture) {}

    void update(float dt) override {
        gatherTouches(m_input, m_keys, m_capture);

        const bool flying = m_input.mode == DragMode::Look;
        const bool useKeys = !m_capture.keyboard;
        const glm::vec3 move = useKeys ? flyDirection(m_keys) : glm::vec3(0.0f);
        const bool fast = useKeys &&
            (m_keys.isKeyPressed(KeyCode::LeftShift) || m_keys.isKeyPressed(KeyCode::RightShift));

        for (auto&& [entity, orbit, transform] : m_scene.view<OrbitCamera, TransformComponent>().each()) {
            applyInput(orbit, m_input);
            if (flying) {
                applyLook(orbit, m_input);
            }
            if (move != glm::vec3(0.0f)) {
                applyMove(orbit, move, fast, dt);
            }

            const glm::vec3 position = orbit.position();
            hierarchy::setWorld(m_scene.registry(), entity, Transform {
                .position = position,
                .rotation = glm::quatLookAt(glm::normalize(orbit.target - position), glm::vec3(0.0f, 1.0f, 0.0f)),
            });
        }

        m_input.rotateDelta = glm::vec2(0.0f);
        m_input.touchRotateDelta = glm::vec2(0.0f);
        m_input.panDelta = glm::vec2(0.0f);
        m_input.lookDelta = glm::vec2(0.0f);
        m_input.scroll = 0.0f;
        m_input.flyScroll = 0.0f;
        m_input.pinch = 1.0f;
    }

private:
    Scene& m_scene;
    OrbitCameraInput& m_input;
    const InputSystem& m_keys;
    const InputCapture& m_capture;
};

}

void OrbitCameraPlugin::build(App& app) {
    auto& input = app.resource<InputSystem>();
    const auto& capture = app.resource<InputCapture>();
    auto& state = app.insertResource<OrbitCameraInput>();

    subscribeInput(input, capture, state);
    app.insertResourceAs<CameraController, OrbitCameraController>(app.world().scene(), state, input, capture);
}

}
