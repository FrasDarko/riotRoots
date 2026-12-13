# terrain: procedural rock terrain from walkable curves (port of the terrainGen reference).
# JSON is used privately, to read and write the terrain description.
riot_engine_module(terrain DETERMINISTIC
    DEPENDS riot::geometry
    PRIVATE_DEPENDS nlohmann_json::nlohmann_json)
