# Tests of prkos::platformer (prkosEngine/motion/platformer).
#
# The speed curves, the jump curves and the climb's rhythm against the prototype's values.
motion_test(platformer_curves_tests platformerCurvesTests.cpp engine.platformer.curves
    platformer-curves-reference.json LIBS prkos::platformer)
# The body's step replayed against runs of the prototype's physics on analytic levels. One program reads
# either fixture: level ground, jumps, walls and crouching; steep ground.
motion_test(platformer_body_tests platformerBodyTests.cpp engine.platformer.ground
    platformer-ground-reference.json LIBS prkos::platformer)
add_test(NAME engine.platformer.slopes
    COMMAND platformer_body_tests "${motion_fixtures}/platformer-slopes-reference.json")
# Which jump a press is, and the jump off a wall: rules of our own.
motion_test(wall_jump_tests wallJumpTests.cpp engine.platformer.wall-jump "" LIBS prkos::platformer)
# Every slope that is climbed, up and down: fast, smooth and by the average of the ground; rules of our own.
motion_test(hill_tests hillTests.cpp engine.platformer.hills "" LIBS prkos::platformer)
