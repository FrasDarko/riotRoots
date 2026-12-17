# level: the authored level document and everything derived from it.
prkos_engine_module(level DETERMINISTIC
    DEPENDS prkos::architecture prkos::buildings prkos::terrain
    PRIVATE_DEPENDS nlohmann_json::nlohmann_json Threads::Threads)
