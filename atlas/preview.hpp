/// @file
/// @brief A bounded Aether sandbox. User edits never change a definition or gameplay instance.
/// @code
/// atlas::Preview effects(root);
/// effects.apply(spawn);
/// effects.advance(frame, budget, history);
/// @endcode
#pragma once
#include "atlas/core.hpp"
#include "prkos/aether/system.hpp"
#include "prkos/sokrat/emission.hpp"
#include <filesystem>
namespace atlas {
namespace fx = prkos::aether;
struct Item {
    Handle handle;
    std::shared_ptr<const fx::EffectDefinition> definition;
    prkos::WorldPoint at{};
    unsigned seed{};
    bool paused{}, stopping{}, expired{};
    double interval{}, until{};
    int repeats{}, active{}, drawn{};
    std::uint32_t serial{};
    std::array<std::optional<double>, 32> edits{};
    std::array<double, 32> effective{};
    Decision latest{};
    double left{}, top{}, right{}, bottom{};
};
class Preview final : private fx::EmissionObserver {
    fx::EffectLibrary library;
    fx::EffectSystem system;
    prkos::sokrat::EmissionBudget budget;
    Id nextRequest{}, frameId{}, revision{};
    int limit{};
    prkos::sokrat::Grant::Reason allocation{};

    History* output{}; ///< Only during beginFrame.
    int allocate(fx::Emission& batch) override;
    void completed(const fx::Emission& batch) override;
    void reapply(Item& item);
    void restart(Item& item);

public:
    static constexpr int maxInstances = 24;
    explicit Preview(const std::filesystem::path& root, int particles = 2048);
    Id session{};
    std::vector<std::string> ids;
    std::array<Item, maxInstances> items{};
    Handle selected{}, solo{};
    int capacity{}, peak{}, updates{}, segments{}, removed{};
    bool obstacle{};
    fx::ObstacleShape wall;
    fx::SimulationTelemetry stats;
    auto definition(int index) const {
        return library.find(ids.at(size_t(index)));
    }
    Item* find(Handle h);
    Item* current() {
        return find(selected);
    }
    bool any() const;
    int overrides() const;
    /// JSON Patch guarded by effect ID and parameter names. No asset writes.
    std::string parameterPatch(Handle instance);
    void pick(prkos::WorldPoint point);
    Status apply(const Command& cmd);
    Status reload(std::string_view text, std::string_view name);
    const fx::FrameProducts& advance(const fx::FrameContext& context, int allowance, History& history,
                                     Id config = 1);
    const fx::Medium& medium() const {
        return system.medium();
    }
    void clear();
};
} // namespace atlas
