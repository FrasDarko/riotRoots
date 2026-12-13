# terrain: procedural rock, land sections and baked relief fields.
riot_engine_module(terrain DETERMINISTIC
    DEPENDS riot::geometry
    PRIVATE_DEPENDS nlohmann_json::nlohmann_json Threads::Threads)
