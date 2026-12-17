/// @file
/// @brief Turn a published level into the ordered list of things the renderer draws.
/// @details This is the one place where the level layer meets the render layer. The renderer itself
/// knows nothing about level documents, so a different game can feed it instances from its own data.
///
/// @code
///   prkos::LevelDocument document = prkos::LevelDocument::load("quay.foundry.json");
///   prkos::ConstructionIslands islands;
///   islands.update(document);                              // run the generators
///
///   std::vector<prkos::paint::Instance> scene;
///   prkos::paint::prepareLevelScene(scene, document, islands);
///   renderer.draw(scene, camera, viewport, appearance);    // every frame; scene is reused
/// @endcode
/// Rebuild the scene only after a committed edit. Camera movement, lighting and resizing reuse it.
#pragma once
#include "prkos/level/constructionIslands.hpp"
#include "prkos/render/painterlyRenderer.hpp"

namespace prkos::paint {
/// @brief Replace the scene with cached architecture and industrial castings in painter order.
/// @pre The published islands correspond to the supplied document revision.
/// @details Instances retain shared immutable mesh ownership, so GPU buffers of unchanged islands
/// survive the next edit. Call on committed edits, independently of camera movement.
void prepareLevelScene(std::vector<Instance>& scene, const LevelDocument& doc,
                       const ConstructionIslands& islands);
} // namespace prkos::paint
