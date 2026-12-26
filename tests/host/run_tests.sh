#!/usr/bin/env bash
# Host tests for the AeroScope native engine. Pure C++17, g++ only --
# no Android SDK / Gradle required.
# Usage: tests/host/run_tests.sh [file.BBL ...]
#   With BBL paths, also runs the real-log regression printer.
set -euo pipefail
cd "$(dirname "$0")/../.."
INC=app/src/main/cpp/aeroscope
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
g++ -std=c++17 -O2 -I "$INC" -o "$OUT/step_grade_test" tests/host/step_grade_test.cpp
"$OUT/step_grade_test"
if [ "$#" -gt 0 ]; then
  g++ -std=c++17 -O2 -I "$INC" -o "$OUT/bbl_regression" tests/host/bbl_regression.cpp
  "$OUT/bbl_regression" "$@"
fi
