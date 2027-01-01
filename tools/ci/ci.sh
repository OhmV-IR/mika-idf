#!/usr/bin/env bash
# The checks that CI runs. The workflows in .github/workflows and the Jenkinsfile both call this, so that they check the
# same things. It installs no tools. From anywhere in the repo, on Linux:
#   bash tools/ci/ci.sh <check>
# The checks are the functions at the bottom. Those marked (IDF) need the environment of ESP-IDF, so run them after
# ". $IDF_PATH/export.sh", or with: eim run "bash tools/ci/ci.sh <check>" v5.5.6
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/../.."
REPO=$PWD

fail() {
    echo "ERROR: $*" >&2
    exit 1
}

# Not "idf.py": eim makes that an alias, which a script does not get
idf() {
    python "${IDF_PATH:?is not set, see the top of this file}/tools/idf.py" "$@"
}

# Fails if generating these files again changed them, or made new ones
unchanged() {
    local changed
    changed=$(git status --porcelain -- "$@")
    if [ -n "$changed" ]; then
        git --no-pager diff -- "$@" | cut -c 1-200 | head -n 100
        fail "these generated files are out of date, make them again and commit:"$'\n'"$changed"
    fi
}

# build <build folder> [idf.py options]. Fails on GCC's warnings about our own code, not libraries. Also fails if it did not
# use the versions in dependencies.lock. With a copy of a library in components/, that file gets an absolute path, and the
# component manager then ignores its versions in every other folder.
build() {
    local folder=$1
    shift
    mkdir -p "$folder"
    idf -B "$folder" "$@" build 2>&1 | tee "$folder/ci-build.log"
    unchanged dependencies.lock
    if grep -E "$REPO/(main|components|bluetooth/main)/[^ ]*: .*warning: " "$folder/ci-build.log" |
        grep -v '/components/ESP32-audioI2S/' | sort -u; then
        fail "GCC warned about the code above"
    fi
}

# (IDF) The firmware, without warnings, and the licence notices that are made from its map
firmware() {
    build build
    python main/ui/licences/make_licences.py
    unchanged main/ui/licences
}

# (IDF) Firmware with every development option on, to compile the code that the normal firmware leaves out
test-firmware() {
    local defaults="sdkconfig;sdkconfig.bench;sdkconfig.audio-test;sdkconfig.curved-title-test"
    defaults+=";sdkconfig.keyboard-test;sdkconfig.settings-test"
    rm -f build-all-options/sdkconfig # Or changes to the files it is made of would be ignored
    build build-all-options -D SDKCONFIG=build-all-options/sdkconfig -D "SDKCONFIG_DEFAULTS=$defaults"
}

# (IDF) Firmware with every feature left out that can be, see docs/configuration.md
minimal-firmware() {
    rm -f build-minimal/sdkconfig # Or changes to the files it is made of would be ignored
    build build-minimal -D SDKCONFIG=build-minimal/sdkconfig -D "SDKCONFIG_DEFAULTS=sdkconfig;sdkconfig.minimal"
}

# (IDF) The firmware of the Bluetooth chip, which is a project of its own. It uses no libraries from the registry
bluetooth-firmware() {
    export IDF_COMPONENT_MANAGER=0
    build bluetooth/build -C bluetooth
}

# CPPCHECK is the command to run, by default "cppcheck-1.5.3". The number is the version of the Python package.
# unix32 because the ESP32 is 32-bit. Without it, cppcheck uses the type sizes of the PC it runs on
cppcheck() {
    local run
    read -ra run <<<"${CPPCHECK:-cppcheck-1.5.3}"
    type -P "${run[0]}" >/dev/null || fail "${run[0]} is not installed"
    command "${run[@]}" --platform=unix32 --enable=warning,performance,portability --check-level=exhaustive \
        --inline-suppr --suppress=missingInclude --quiet --error-exitcode=1 -j "$(nproc)" \
        -i components/ESP32-audioI2S -i main/ui/fonts -i main/ui/images \
        main components bluetooth/main
}

# (IDF, with esp-clang) The checks are listed in .clang-tidy
clang-tidy() {
    # Another clang-tidy, such as the one of Linux, does not know the ESP32. type -P, because this function has its name
    [[ "$(type -P clang-tidy || true)" == *esp-clang* ]] || fail "esp-clang is not installed"
    # clang-tidy only needs the compiler options of each file, so nothing is built
    idf -B build-clang -D IDF_TOOLCHAIN=clang reconfigure
    run-clang-tidy -quiet -p build-clang -header-filter="^$REPO/(main|components)/" \
        "^$REPO/(main|components/(?!ESP32-audioI2S/))(?!.*/(fonts|images)/)"
    # The Bluetooth chip's own project
    IDF_COMPONENT_MANAGER=0 idf -C bluetooth -B bluetooth/build-clang -D IDF_TOOLCHAIN=clang reconfigure
    run-clang-tidy -quiet -p bluetooth/build-clang -header-filter="^$REPO/(bluetooth/main|components)/" \
        "^$REPO/bluetooth/main/"
}

# The tests in tests/. The results are also in tests/build/junit.xml
unit-tests() {
    cd tests
    cmake --preset test
    cmake --build --preset test --parallel "$(nproc)"
    ctest --preset test --output-junit junit.xml
}

# The screens against their Figma frames, then swipes and leaks. Needs gcc-multilib, because it builds 32-bit
ui-check() {
    export CMAKE_GENERATOR=Ninja
    python3 tools/ui_check/check.py --selftest
    python3 tools/ui_check/check.py --all
    python3 tools/ui_check/check.py --test
}

# The board check tool, with a pretended board
bench-selftest() {
    python3 tools/bench/bench.py selftest
}

# The LVGL fonts, made again from the .ttf files. Needs Node.js, and downloads the converter with npx
fonts() {
    python3 main/ui/fonts/make_fonts.py
    unchanged main/ui/fonts
}

case "${1:-}" in
    firmware | test-firmware | minimal-firmware | bluetooth-firmware | cppcheck | clang-tidy | unit-tests | ui-check | bench-selftest | fonts) "$1" ;;
    *) fail "usage: ci.sh firmware|test-firmware|minimal-firmware|bluetooth-firmware|cppcheck|clang-tidy|unit-tests|ui-check|bench-selftest|fonts" ;;
esac
