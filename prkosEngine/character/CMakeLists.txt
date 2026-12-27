# character: a body and a skin together — models that follow a rig's pose, and the skins on disk.
prkos_engine_module(character DEPENDS prkos::math prkos::model prkos::rig prkos::biped prkos::crawler prkos::figures prkos::bipedShell
    PRIVATE_DEPENDS nlohmann_json::nlohmann_json)
