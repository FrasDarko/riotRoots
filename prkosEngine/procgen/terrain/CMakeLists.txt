# terrain: procedural rock terrain from walkable curves (see README.md and DETERMINISM.md).
# JSON is used privately, to read and write the terrain description.
prkos_engine_module(terrain DETERMINISTIC
    PRIVATE_DEPENDS nlohmann_json::nlohmann_json)
