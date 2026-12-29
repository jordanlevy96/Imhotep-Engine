#!/usr/bin/env bash
# Run the golden-image render tests (CTest label "render").
#
#   scripts/render-tests.sh            build, then compare frames with tests/render/references/<platform>/
#   scripts/render-tests.sh --update   build, then overwrite the references with fresh captures
#   scripts/render-tests.sh -R editor  extra arguments go to ctest
#
# BUILD_DIR (default: build) picks the build folder. On Linux without a display the tests run under
# xvfb-run. Failures leave actual.png, diff.png and compare.png in <build>/render-tests/<test>/.
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
build_dir="${BUILD_DIR:-$repo_root/build}"
ctest_args=()

for arg in "$@"; do
    case "$arg" in
        --update) export IMHOTEP_UPDATE_RENDER_REFERENCES=1 ;;
        -h|--help) sed -n '2,10p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) ctest_args+=("$arg") ;;
    esac
done

if [[ ! -f "$build_dir/CMakeCache.txt" ]]; then
    cmake -S "$repo_root" -B "$build_dir" -DCMAKE_BUILD_TYPE=Debug
fi
cmake --build "$build_dir" --parallel

run=(ctest --test-dir "$build_dir" -L render --output-on-failure "${ctest_args[@]+"${ctest_args[@]}"}")
if [[ "$(uname -s)" == "Linux" && -z "${DISPLAY:-}" && -z "${WAYLAND_DISPLAY:-}" ]]; then
    if ! command -v xvfb-run >/dev/null; then
        echo "No display and no xvfb-run. Install Xvfb (Ubuntu: sudo apt-get install xvfb) or run with a display." >&2
        exit 1
    fi
    run=(xvfb-run -a -s "-screen 0 1920x1200x24 -noreset" "${run[@]}")
fi

status=0
"${run[@]}" || status=$?

if [[ "${IMHOTEP_UPDATE_RENDER_REFERENCES:-}" == "1" ]]; then
    echo
    echo "References updated. Review them with: git status tests/render/references"
elif [[ $status -ne 0 ]]; then
    echo
    echo "Render differences are in $build_dir/render-tests/<test>/compare.png (reference | actual | diff)."
    echo "If a change is intended: scripts/render-tests.sh --update, then commit the new reference."
fi
exit $status
