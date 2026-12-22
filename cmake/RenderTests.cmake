# Golden-image render tests: capture a frame, compare it with tests/render/references/<platform>/<name>.png.
#
#   imhotep_add_render_test(<name>
#       TARGET <executable target>       # run from the build folder
#       ARGS <args...>                   # @OUT_DIR@ is replaced with the test's output folder
#       CAPTURE_FILE <file>              # image the command writes inside @OUT_DIR@
#       [COMPARE_ARGS <args...>])        # e.g. --channel-delta 12 --max-diff-fraction 0.001
#
# Tests get the "render" label. They need a display (xvfb-run on headless Linux); use
# scripts/render-tests.sh, which also handles updating references.

if(APPLE)
    set(IMHOTEP_RENDER_PLATFORM "macos")
elseif(WIN32)
    set(IMHOTEP_RENDER_PLATFORM "windows")
else()
    # Linux references come from Mesa's software rasterizer (llvmpipe), the same one CI uses,
    # so they do not depend on the local GPU driver.
    set(IMHOTEP_RENDER_PLATFORM "linux")
endif()
set(IMHOTEP_RENDER_REFERENCE_DIR "${CMAKE_SOURCE_DIR}/tests/render/references/${IMHOTEP_RENDER_PLATFORM}")
set(IMHOTEP_RENDER_OUTPUT_DIR "${CMAKE_BINARY_DIR}/render-tests")

function(imhotep_add_render_test name)
    cmake_parse_arguments(RT "" "TARGET;CAPTURE_FILE" "ARGS;COMPARE_ARGS" ${ARGN})
    if(NOT RT_TARGET OR NOT RT_CAPTURE_FILE)
        message(FATAL_ERROR "imhotep_add_render_test(${name}) needs TARGET and CAPTURE_FILE")
    endif()

    list(JOIN RT_ARGS "|" captureArgs)
    list(JOIN RT_COMPARE_ARGS "|" compareArgs)
    add_test(NAME render.${name}
        COMMAND ${CMAKE_COMMAND}
            "-DCAPTURE_COMMAND=$<TARGET_FILE:${RT_TARGET}>|${captureArgs}"
            "-DCAPTURE_FILE=${RT_CAPTURE_FILE}"
            "-DWORKING_DIR=${CMAKE_BINARY_DIR}"
            "-DOUT_DIR=${IMHOTEP_RENDER_OUTPUT_DIR}/${name}"
            "-DREFERENCE=${IMHOTEP_RENDER_REFERENCE_DIR}/${name}.png"
            "-DCOMPARE=$<TARGET_FILE:imhotep-render-compare>"
            "-DCOMPARE_ARGS=${compareArgs}"
            -P "${CMAKE_SOURCE_DIR}/cmake/RunRenderTest.cmake")
    set_tests_properties(render.${name} PROPERTIES
        LABELS render
        TIMEOUT 90
        SKIP_REGULAR_EXPRESSION "RENDER_TEST_SKIPPED")
    if(NOT APPLE AND NOT WIN32)
        set_tests_properties(render.${name} PROPERTIES
            ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;GALLIUM_DRIVER=llvmpipe")
    endif()
endfunction()
