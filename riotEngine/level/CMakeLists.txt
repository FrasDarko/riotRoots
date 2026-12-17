# level: the authored level document and everything derived from it.
riot_engine_module(level DETERMINISTIC
    DEPENDS riot::architecture riot::buildings riot::terrain
    PRIVATE_DEPENDS nlohmann_json::nlohmann_json Threads::Threads)
