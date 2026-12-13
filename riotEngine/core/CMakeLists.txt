# core: identity, deterministic seeds and build information. Depends on nothing.
riot_engine_module(core DETERMINISTIC)
set_property(SOURCE src/buildInfo.cpp PROPERTY COMPILE_DEFINITIONS RIOT_VERSION="${RIOT_ENGINE_VERSION}")
