# core: identity, deterministic seeds and build information. Depends on nothing.
prkos_engine_module(core DETERMINISTIC)
set_property(SOURCE src/buildInfo.cpp PROPERTY COMPILE_DEFINITIONS PRKOS_VERSION="${PRKOS_ENGINE_VERSION}")
