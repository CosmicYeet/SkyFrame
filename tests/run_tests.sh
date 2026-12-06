#!/bin/sh
# Host unit tests: each is compiled and run; the first failure stops the script.
set -eu
cd "$(dirname "$0")/.."
dir=$(mktemp -d /tmp/skyframe_tests_XXXXXX)
trap 'rm -rf "$dir"' EXIT
# On Windows (MSYS2) the compiler adds .exe to the output: run that file, not the name given.
x=""
case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) x=.exe ;; esac

run() {   # run NAME [cc arguments...]
    name=$1; shift
    cc -std=c11 -Wall -Wextra "$@" -lm -o "$dir/$name$x"
    "$dir/$name$x"
}
E=components/skyframe_engine
CJSON=managed_components/espressif__cjson/cJSON

run engine     -I$E/include tests/test_engine.c $E/skyframe_engine.c
run urls       -Icomponents/skyframe_net/include tests/test_urls.c components/skyframe_net/skyframe_urls.c
run photos     -Icomponents/skyframe_screens/include tests/test_photos.c components/skyframe_screens/skyframe_photos.c
run controller -I$E/include tests/test_controller.c $E/skyframe_controller.c $E/skyframe_engine.c
run image      -Icomponents/skyframe_screens/include tests/test_image.c components/skyframe_screens/skyframe_image.c
run config     -Werror -Icomponents/skyframe_config/include tests/test_config.c components/skyframe_config/skyframe_config.c
run today      -I$E/include tests/test_today.c $E/skyframe_today.c
run update     -Icomponents/skyframe_update/include -I$CJSON tests/test_update.c components/skyframe_update/skyframe_update_manifest.c $CJSON/cJSON.c
run orbit      -I$E/include tests/test_orbit.c $E/skyframe_orbit.c
run routes     -Icomponents/skyframe_net/include -I$E/include -I$CJSON tests/test_routes.c components/skyframe_net/skyframe_routes.c $CJSON/cJSON.c
run lifetime   -O1 -I$E/include tests/test_lifetime.c $E/skyframe_lifetime.c $E/skyframe_today.c
run forecast   -I$E/include tests/test_forecast.c $E/skyframe_forecast.c
run weather    -Icomponents/skyframe_net/include -I$CJSON tests/test_weather.c components/skyframe_net/skyframe_weather.c $CJSON/cJSON.c
run logbuf     -Werror -I$E/include tests/test_logbuf.c $E/skyframe_logbuf.c
echo "All unit tests passed"
