# Tests of prkos::crawler (prkosEngine/motion/crawler).
motion_test(crawler_rig_tests crawlerRigTests.cpp engine.crawler.rig crawler-rig-reference.json LIBS prkos::crawler)

# The runs: one program, a fixture for each group of runs.
prkos_engine_test_program(crawler_motion_tests crawlerMotionTests.cpp
    LIBS prkos::crawler nlohmann_json::nlohmann_json)
foreach(set floor shapes walls slabs steps fall)
    add_test(NAME engine.crawler.${set}
        COMMAND crawler_motion_tests "${motion_fixtures}/crawler-${set}-reference.json" engine.crawler.${set})
endforeach()
