#pragma once

#include "InputTypes.h"
#include <queue>
#include <array>
#include <functional>
#include <span>
#include <vector>

#include "entt/container/dense_map.hpp"
#include "entt/core/fwd.hpp"
#include "entt/core/type_info.hpp"

namespace ailo {

class InputSystem {
public:
    InputSystem() = default;
    ~InputSystem() = default;

    void processEvents();
    bool hasEvents() const { return !m_eventQueue.empty(); }
    bool pollEvent(Event& outEvent);
    void pushEvent(Event&& event);

    bool isKeyPressed(KeyCode key) const;
    bool pressedThisFrame(KeyCode key) const;
    bool releasedThisFrame(KeyCode key) const;
    bool isMouseButtonPressed(MouseButton button) const;
    bool mouseButtonPressedThisFrame(MouseButton button) const;
    bool mouseButtonReleasedThisFrame(MouseButton button) const;
    void getMousePosition(double& x, double& y) const;
    void getMouseDelta(double& deltaX, double& deltaY) const;

    std::span<const Touch> touches() const { return m_touches; }
    const Touch* touch(uint32_t id) const;

    void clearEvents() { m_eventQueue = std::queue<Event>(); }

    template<typename T>
    void subscribe(std::function<void(const T&)> callback) {
        auto id = entt::type_hash<T>::value();
        m_subscribers[id].emplace_back([cb = std::move(callback)](const void* e) {
            cb(*static_cast<const T*>(e));
        });
    }

private:
    std::queue<Event> m_eventQueue;
    entt::dense_map<entt::id_type, std::vector<std::function<void(const void*)>>> m_subscribers;

    std::array<bool, 512> m_keyStates{};
    std::array<bool, 512> m_keysPressedThisFrame{};
    std::array<bool, 512> m_keysReleasedThisFrame{};
    std::array<bool, 8> m_mouseButtonStates{};
    std::array<bool, 8> m_mouseButtonPressedThisFrame{};
    std::array<bool, 8> m_mouseButtonReleasedThisFrame{};
    double m_mouseX = 0.0;
    double m_mouseY = 0.0;
    bool m_hasMousePosition = false;
    double m_mouseDeltaX = 0.0;
    double m_mouseDeltaY = 0.0;
    std::vector<Touch> m_touches;

    template<typename T>
    void notify(const T& e) {
        auto it = m_subscribers.find(entt::type_hash<T>::value());
        if (it != m_subscribers.end()) {
            for (auto& cb : it->second) {
                cb(&e);
            }
        }
    }

    void onEvent(Event&);
    void onKeyPressed(KeyPressedEvent&);
    void onKeyReleased(KeyReleasedEvent&);
    void onMouseButtonPressed(MouseButtonPressedEvent&);
    void onMouseButtonReleased(MouseButtonReleasedEvent&);
    void onMouseMoved(MouseMovedEvent&);
    void onTouchPressed(TouchPressedEvent&);
    void onTouchMoved(TouchMovedEvent&);
    void onTouchReleased(TouchReleasedEvent&);
    Touch* findDownTouch(uint32_t id);
};


struct InputCapture {
    bool mouse = false;
    bool keyboard = false;
};

} // namespace ailo
