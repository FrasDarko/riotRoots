# terrainPaint: turns a terrain scene and a material into pictures (CPU, no window or GPU needed).
# The engine bakes these pictures into tiles once per edit or level load and then only draws
# textured quads, which is what keeps the terrain cheap on weak graphics hardware.
prkos_engine_module(terrainPaint DETERMINISTIC
    DEPENDS prkos::terrain
    PRIVATE_DEPENDS nlohmann_json::nlohmann_json Threads::Threads)
