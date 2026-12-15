foreach(required AEGISUB_EXE SCENARIO_FILE SMOKE_DIR WORKING_DIR)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "${required} is required")
    endif()
endforeach()
if(NOT EXISTS "${AEGISUB_EXE}")
    message(FATAL_ERROR "AEGISUB_EXE does not name a built Aegisub executable")
endif()
if(NOT EXISTS "${SCENARIO_FILE}")
    message(FATAL_ERROR "SCENARIO_FILE does not name a GUI scenario")
endif()

file(REMOVE_RECURSE "${SMOKE_DIR}")
file(MAKE_DIRECTORY "${SMOKE_DIR}")

function(run_scenario host case_name scenario_file expected_exit)
    set(case_dir "${SMOKE_DIR}/${case_name}")
    file(MAKE_DIRECTORY "${case_dir}")
    set(command
        "${AEGISUB_EXE}"
        "--${host}" run
        --scenario "${scenario_file}"
        --artifacts "${case_dir}"
        --profile-dir "${case_dir}/profile")
    list(APPEND command ${ARGN})

    # The process timeout is intentionally independent of the scenario's
    # per-step budget, so a hung wx event loop cannot leave this smoke running
    # indefinitely.
    execute_process(
        COMMAND ${command}
        WORKING_DIRECTORY "${WORKING_DIR}"
        TIMEOUT 90
        RESULT_VARIABLE result
        OUTPUT_FILE "${case_dir}/process.stdout.log"
        ERROR_FILE "${case_dir}/process.stderr.log")
    if(NOT "${result}" STREQUAL "${expected_exit}")
        file(READ "${case_dir}/process.stdout.log" stdout)
        file(READ "${case_dir}/process.stderr.log" stderr)
        message(FATAL_ERROR
            "Scenario '${case_name}' exited with ${result}, expected ${expected_exit}\n"
            "stdout:\n${stdout}\n"
            "stderr:\n${stderr}")
    endif()
    if(host STREQUAL "gui-test" AND NOT EXISTS "${case_dir}/ready.json")
        message(FATAL_ERROR
            "Scenario '${case_name}' did not produce ready.json")
    endif()

    file(READ "${case_dir}/result.json" result_json)
    string(JSON passed GET "${result_json}" passed)
    string(JSON exit_code GET "${result_json}" exit_code)
    if(expected_exit EQUAL 0)
        set(expected_passed ON)
    else()
        set(expected_passed OFF)
    endif()
    if(NOT exit_code STREQUAL expected_exit OR NOT passed STREQUAL expected_passed)
        message(FATAL_ERROR "Unexpected result for '${case_name}': ${result_json}")
    endif()
    string(JSON timed_out ERROR_VARIABLE timeout_error GET "${result_json}" timed_out)
    if(NOT timeout_error AND timed_out)
        message(FATAL_ERROR
            "Scenario '${case_name}' reported a timeout: ${result_json}")
    endif()
    string(JSON result_host ERROR_VARIABLE host_error GET "${result_json}" host)
    if(host_error OR NOT result_host STREQUAL host)
        message(FATAL_ERROR
            "Scenario '${case_name}' has an invalid host: ${result_json}")
    endif()
endfunction()

run_scenario(gui-test command "${SCENARIO_FILE}" 0)

# Keep a real AutomationStepExecutor check beside the command scenario. The
# output path is supplied at runtime so the checked-in scenario remains free
# of machine-specific paths.
if(DEFINED AUTOMATION_SCENARIO_FILE)
    set(automation_scenario "${AUTOMATION_SCENARIO_FILE}")
else()
    set(automation_scenario
        "${CMAKE_CURRENT_LIST_DIR}/scenarios/gui-run-automation.json")
endif()
if(NOT EXISTS "${automation_scenario}")
    message(FATAL_ERROR "GUI automation scenario does not exist: ${automation_scenario}")
endif()
set(automation_dir "${SMOKE_DIR}/automation")
set(automation_output "${automation_dir}/output.ass")
run_scenario(gui-test automation "${automation_scenario}" 0
    --input "output=${automation_output}")

if(NOT EXISTS "${automation_output}")
    message(FATAL_ERROR "GUI automation smoke did not save its subtitle output")
endif()
file(READ "${automation_output}" automation_output_text)
string(FIND "${automation_output_text}" "GUI automation smoke mutation" mutation_offset)
if(mutation_offset EQUAL -1)
    message(FATAL_ERROR
        "GUI automation smoke output did not contain the expected mutation")
endif()

file(READ "${automation_dir}/result.json" automation_result)
string(JSON step_action ERROR_VARIABLE step_error GET "${automation_result}" steps 0 action)
if(step_error OR NOT step_action STREQUAL "run_automation")
    message(FATAL_ERROR
        "GUI automation smoke did not execute a run_automation step: ${automation_result}")
endif()
string(JSON output_saved ERROR_VARIABLE output_error GET "${automation_result}" steps 0 output_saved)
if(output_error OR NOT output_saved)
    message(FATAL_ERROR
        "GUI automation smoke did not report output_saved=true: ${automation_result}")
endif()

function(check_macro_outcome macro expected_exit)
    set(scenario "${SMOKE_DIR}/${macro}.json")
    file(CONFIGURE OUTPUT "${scenario}" CONTENT [=[
        {
          "version": 1,
          "name": "macro-@macro@",
          "default_timeout_ms": 30000,
          "resources": {"script": "", "subtitle": "", "output": ""},
          "steps": [{"action": "run_automation", "macro": "@macro@",
                     "script": "script", "subtitle": "subtitle", "output_subtitle": "output"}]
        }
    ]=] @ONLY)
    foreach(host IN ITEMS headless gui-test)
        set(case_name "${host}-${macro}")
        set(case_dir "${SMOKE_DIR}/${case_name}")
        run_scenario("${host}" "${case_name}" "${scenario}" "${expected_exit}"
            --input "script=${CMAKE_CURRENT_LIST_DIR}/fixtures/macro-outcomes.lua"
            --input "subtitle=${CMAKE_CURRENT_LIST_DIR}/trim-selected-input.ass"
            --input "output=${case_dir}/output.ass")
        file(READ "${case_dir}/result.json" report)
        string(JSON step GET "${report}" steps 0)
        string(JSON code GET "${step}" exit_code)
        string(JSON status GET "${step}" status)
        string(JSON passed GET "${step}" passed)
        string(JSON saved GET "${step}" output_saved)
        string(JSON found GET "${step}" feature_found)
        if(NOT found OR NOT code STREQUAL expected_exit)
            message(FATAL_ERROR "Unexpected macro result for ${case_name}: ${step}")
        endif()
        if(expected_exit EQUAL 0)
            if(NOT passed OR NOT status STREQUAL "passed" OR NOT saved OR NOT EXISTS "${case_dir}/output.ass")
                message(FATAL_ERROR "No-op macro did not complete: ${step}")
            endif()
        elseif(passed OR NOT status STREQUAL "failed" OR saved OR EXISTS "${case_dir}/output.ass")
            message(FATAL_ERROR "Unsuccessful macro reported success or saved output: ${step}")
        endif()
    endforeach()
endfunction()

check_macro_outcome(fail 41)
check_macro_outcome(cancel 43)
check_macro_outcome(noop 0)
