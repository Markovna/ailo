#pragma once

#include <concepts>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

#include "Simulation.h"
#include "System.h"
#include "Time.h"
#include "World.h"

namespace ailo {

// Always present in the world. Any system can request exit by taking AppControl&.
struct AppControl {
    bool exitRequested = false;
    void requestExit() { exitRequested = true; }
};

struct Tick {
    uint64_t current;
};

class App;

// A plugin is any type with `void build(App&)`. It inserts resources, among them implementations of the interfaces that
// an Application calls (e.g. SceneRenderer), wires them together, and adds systems to the Simulation.
// Whatever build looks up must already be inserted: a missing required resource throws, a missing optional one stays null.
// Plugins are plain structs (usually aggregates carrying their settings, e.g. `RenderPlugin { .shadowMapSize = 2048 }`).
// The App keeps the plugin alive for its whole lifetime, so what it inserts may capture `this`.
template<typename P>
concept Plugin = requires(P& plugin, App& app) {
    { plugin.build(app) } -> std::same_as<void>;
};

class App {
public:
    App();
    ~App();

    App(const App&) = delete;
    App& operator=(const App&) = delete;

    // Builds the plugin immediately. Adding the same plugin type twice is a no-op.
    template<Plugin P>
    App& addPlugin(P plugin) {
        if (m_running) {
            throw std::logic_error("App::addPlugin called while the app is running");
        }
        if (!m_pluginTypes.insert(entt::type_hash<P>::value()).second) {
            return *this;
        }

        auto holder = std::make_unique<PluginHolder<P>>(std::move(plugin));
        P& stored = holder->plugin;
        m_plugins.push_back(std::move(holder));
        stored.build(*this);
        return *this;
    }

    template<Plugin P>
    bool hasPlugin() const {
        return m_pluginTypes.contains(entt::type_hash<P>::value());
    }

    template<typename T, typename... Args>
    T& insertResource(Args&&... args) {
        return m_world.insertResource<T>(std::forward<Args>(args)...);
    }

    template<typename T>
    std::remove_cvref_t<T>& insertResource(T&& value) {
        return m_world.insertResource(std::forward<T>(value));
    }

    template<typename B, typename D, typename... Args>
        requires std::derived_from<D, B>
    D& insertResourceAs(Args&&... args) {
        return m_world.insertResourceAs<B, D>(std::forward<Args>(args)...);
    }

    // Resolves the parameters of f now, so the resources it needs must already be inserted. Throws if one is missing,
    // naming the system and the resource. A T* parameter stays null if T is inserted later.
    // For flows that call a system at a point that isn't a Stage. Other systems are added to the Simulation.
    template<typename F>
    BoundSystem bind(F&& f, std::string_view name = {}) {
        return bindSystem(m_world, std::forward<F>(f), name);
    }

    template<typename T>
    T& resource() { return m_world.resource<T>(); }

    template<typename T>
    T* tryResource() { return m_world.tryResource<T>(); }

    World& world() { return m_world; }

    void run();

private:
    struct PluginHolderBase {
        virtual ~PluginHolderBase() = default;
    };

    template<typename P>
    struct PluginHolder final : PluginHolderBase {
        explicit PluginHolder(P&& plugin) : plugin(std::move(plugin)) {}
        P plugin;
    };

    // The world is destroyed before the plugins, which its resources may refer to.
    std::vector<std::unique_ptr<PluginHolderBase>> m_plugins;
    std::unordered_set<entt::id_type> m_pluginTypes;
    World m_world;
    bool m_running = false;
};

}
