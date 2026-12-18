# Tests of prkos::biped's motion (prkosEngine/motion/biped): its tuning tables, shared helpers and generators.
motion_test(biped_tuning_tests bipedTuningTests.cpp engine.biped.tuning biped-tuning-reference.json LIBS prkos::biped)
motion_test(biped_helpers_tests bipedHelpersTests.cpp engine.biped.helpers biped-helpers-reference.json LIBS prkos::biped)
motion_test(biped_bat_tests bipedBatTests.cpp engine.biped.bat biped-bat-reference.json LIBS prkos::biped)
motion_test(biped_idle_tests bipedIdleTests.cpp engine.biped.idle biped-idle-reference.json LIBS prkos::biped)
