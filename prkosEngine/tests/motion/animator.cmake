# Tests of prkos::animator (prkosEngine/motion/animator).
#
# The animation driver replayed against runs of the prototype's player (step and animate) on analytic
# levels: one fixture and one test per scenario, one program for all.
motion_test(animator_tests animatorTests.cpp engine.animator.stand-walk-run-stop animator-stand-walk-run-stop.json LIBS prkos::animator)
add_test(NAME engine.animator.probes COMMAND animator_tests "${motion_fixtures}/animator-probes.json")
foreach(scenario
    turn-back
    walk-run-walk
    crouch
    crouch-from-run
    jump-tap-held
    jump-running
    double-jump
    hard-landing-roll
    hard-landing-stand
    fall-walk-off
    coyote
    uneven-frames
    wall-slide-jump
    wall-open-jump
    aerial
    aerial-run
    aerial-coyote
    wall-aerial-back
    climb-walk
    climb-run
    climb-leave
    climb-hold-jump
    climb-left
    hill
    hill-walk-back
    steep-wall
    slope-down-fast
    slope-down-slow
    slide-against
    slide-left
    slope-left-fast
    swing-tap-stand
    swing-charged-hold
    swing-charged-jump-mode
    swing-aim-up
    swing-aim-down
    swing-aim-fwdup
    swing-aim-fwddown
    swing-run
    swing-walk-delay
    swing-air
    swing-land-mid
    swing-cut-climb
    swing-cut-wall
    look-stand
    look-walk
    style-0
    style-1
    style-swing-0)
    add_test(NAME engine.animator.${scenario}
        COMMAND animator_tests "${motion_fixtures}/animator-${scenario}.json")
endforeach()
# Ground no one can stand on: the body slips down it, and whatever it does the pose stays with the body.
prkos_engine_test_program(steep_face_tests steepFaceTests.cpp LIBS prkos::animator)
add_test(NAME engine.platformer.faces COMMAND steep_face_tests faces)
set_tests_properties(engine.platformer.faces PROPERTIES TIMEOUT 120)
add_test(NAME engine.animator.sanity COMMAND steep_face_tests sanity)

prkos_engine_test_program(action_motion_tests actionMotionTests.cpp LIBS prkos::animator)
add_test(NAME engine.animator.action COMMAND action_motion_tests)
