/// @file
/// @brief Instanced vegetation pass. Upload once per field edit, then draw borrowed textures.
/// @code
///   prkos::paint::FieldRenderer renderer(device,compositor,assets);
///   renderer.upload(library,field);
///   auto* image=renderer.draw(field,view);
/// @endcode
#pragma once
#include "prkos/procgen/vegetation/field.hpp"
#include <SDL3/SDL.h>
#include <memory>

namespace prkos::paint {
/// @brief Last submission, excluding render target memory.
struct FieldStats {
    std::size_t visited{}, sources{}, draws{}, triangles{}, staticBytes{}, uniformBytes{};
};
/// @brief Main-thread renderer. The device and compositor must outlive the pass.
class FieldRenderer {
public:
    FieldRenderer(SDL_GPUDevice* gpu, SDL_Renderer* renderer, const std::filesystem::path& assets);
    ~FieldRenderer();
    /// @brief The field must remain unchanged until the next upload.
    void upload(const vegetation::Library& library, const vegetation::Field& field);
    /// @return Borrowed transparent texture until the next draw.
    SDL_Texture* draw(const vegetation::Field& field, vegetation::View& view);
    /// Draw an existing selection. Sorted root indices drawn as 3D models skip the flower pass.
    /// The rear layer has a separate target so both textures remain valid through presentation.
    SDL_Texture* drawSelected(const vegetation::Field& field, const vegetation::View& view,
                              const vegetation::Visible& visible, std::span<const std::uint32_t> models,
                              vegetation::Plane targetPlane = vegetation::Plane::Ground);
    /// @brief Read the latest draw counters without stalling the GPU.
    const FieldStats& stats() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
} // namespace prkos::paint
