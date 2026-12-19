# terrainContact: what buildings set into the rock leave on it and on themselves where they meet.
prkos_engine_module(terrainContact DETERMINISTIC
    DEPENDS prkos::geometry prkos::terrain prkos::buildings
    PRIVATE_DEPENDS Threads::Threads)
