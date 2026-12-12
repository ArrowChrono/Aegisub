# Before gtest-run is built, discovery only registers a placeholder.
if(DEFINED gtest-run_TESTS)
    set_tests_properties(perspective_apply_plan.costed_preview_stays_inside_mouse_move_budget
        PROPERTIES RUN_SERIAL TRUE)
endif()
