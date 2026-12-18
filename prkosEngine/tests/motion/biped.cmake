# Tests of prkos::biped's motion (prkosEngine/motion/biped): its tuning tables, shared helpers and generators.
motion_test(biped_tuning_tests bipedTuningTests.cpp engine.biped.tuning biped-tuning-reference.json LIBS prkos::biped)
motion_test(biped_helpers_tests bipedHelpersTests.cpp engine.biped.helpers biped-helpers-reference.json LIBS prkos::biped)
motion_test(biped_bat_tests bipedBatTests.cpp engine.biped.bat biped-bat-reference.json LIBS prkos::biped)
motion_test(biped_idle_tests bipedIdleTests.cpp engine.biped.idle biped-idle-reference.json LIBS prkos::biped)
# The gait: one program, a fixture per group of scenarios.
motion_test(biped_gait_tests bipedGaitTests.cpp engine.biped.gait.steady biped-gait-steady.json LIBS prkos::biped)
foreach(part loads changes start ground)
    add_test(NAME engine.biped.gait.${part} COMMAND biped_gait_tests "${motion_fixtures}/biped-gait-${part}.json")
endforeach()
# The air and the landing: one program, a fixture per group of scenarios.
motion_test(biped_air_tests bipedAirTests.cpp engine.biped.air.flight biped-air-flight.json LIBS prkos::biped)
foreach(part double landing)
    add_test(NAME engine.biped.air.${part} COMMAND biped_air_tests "${motion_fixtures}/biped-air-${part}.json")
endforeach()
