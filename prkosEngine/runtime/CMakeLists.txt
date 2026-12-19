# runtime: joins a published level to the renderer.
prkos_engine_module(runtime DEPENDS prkos::level prkos::render prkos::terrainContact
    PRIVATE_DEPENDS Threads::Threads)
