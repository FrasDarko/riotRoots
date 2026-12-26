# layers: a biped's pose put together from layers, each with a driver of its own.
prkos_engine_module(layers DETERMINISTIC
    DEPENDS prkos::math prkos::rig prkos::biped prkos::platformer prkos::animator
    PRIVATE_DEPENDS nlohmann_json::nlohmann_json)
