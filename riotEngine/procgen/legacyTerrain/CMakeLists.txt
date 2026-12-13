# legacyTerrain: the previous rock generator. Scheduled for removal; replaced by procgen/terrain.
riot_engine_module(legacyTerrain DETERMINISTIC
    DEPENDS riot::geometry
    PRIVATE_DEPENDS nlohmann_json::nlohmann_json Threads::Threads)
