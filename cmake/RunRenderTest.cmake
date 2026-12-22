# Runs one golden-image render test (called by CTest through imhotep_add_render_test).
#
# Inputs (-D):
#   CAPTURE_COMMAND  capture command line, arguments separated by "|"
#   CAPTURE_FILE     image the command writes, relative to OUT_DIR
#   WORKING_DIR      where to run the command (build/, so ../res/ resolves)
#   OUT_DIR          per-test output folder, emptied first
#   REFERENCE        reference PNG for this platform
#   COMPARE          imhotep-render-compare executable
#   COMPARE_ARGS     extra compare arguments, separated by "|"
# Set the environment variable IMHOTEP_UPDATE_RENDER_REFERENCES=1 to overwrite the reference instead.

cmake_minimum_required(VERSION 3.12)

foreach(var CAPTURE_COMMAND CAPTURE_FILE WORKING_DIR OUT_DIR REFERENCE COMPARE)
    if(NOT DEFINED ${var})
        message(FATAL_ERROR "RunRenderTest.cmake needs -D${var}")
    endif()
endforeach()

file(REMOVE_RECURSE "${OUT_DIR}")
file(MAKE_DIRECTORY "${OUT_DIR}")

string(REPLACE "@OUT_DIR@" "${OUT_DIR}" CAPTURE_COMMAND "${CAPTURE_COMMAND}")
string(REPLACE "|" ";" captureCommand "${CAPTURE_COMMAND}")
execute_process(
    COMMAND ${captureCommand}
    WORKING_DIRECTORY "${WORKING_DIR}"
    RESULT_VARIABLE captureResult
    OUTPUT_VARIABLE captureOutput
    ERROR_VARIABLE captureOutput
)
if(NOT captureResult EQUAL 0)
    message("${captureOutput}")
    message(FATAL_ERROR "Render capture failed (exit ${captureResult}): ${captureCommand}")
endif()

set(compareCommand "${COMPARE}" "${OUT_DIR}/${CAPTURE_FILE}" "${REFERENCE}" --out-dir "${OUT_DIR}")
if(DEFINED COMPARE_ARGS AND NOT COMPARE_ARGS STREQUAL "")
    string(REPLACE "|" ";" compareArgs "${COMPARE_ARGS}")
    list(APPEND compareCommand ${compareArgs})
endif()
if("$ENV{IMHOTEP_UPDATE_RENDER_REFERENCES}" STREQUAL "1")
    list(APPEND compareCommand --update)
endif()

execute_process(COMMAND ${compareCommand} RESULT_VARIABLE compareResult)
# The raw capture is large and actual.png holds the same pixels.
file(REMOVE "${OUT_DIR}/${CAPTURE_FILE}")
if(NOT compareResult EQUAL 0)
    message(FATAL_ERROR "Rendered image does not match ${REFERENCE}")
endif()
