# Editable section models on the engine's biped.
prkos_engine_module(bipedShell DETERMINISTIC
    DEPENDS prkos::construction prkos::math prkos::model prkos::rig prkos::biped
    PRIVATE_DEPENDS nlohmann_json::nlohmann_json)
