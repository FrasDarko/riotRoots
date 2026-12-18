# Tests of prkos::ballistics (prkosEngine/motion/ballistics).
#
# A ball's flights, its path ahead, the pitch and the swept hit against the prototype's values.
motion_test(ballistics_tests ballisticsTests.cpp engine.ballistics.reference ballistics-reference.json
    LIBS prkos::ballistics)
