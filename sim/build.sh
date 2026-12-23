#!/bin/sh
# Baut den Simulator. Aufruf: sim/build.sh <vorverarbeiteter Sketch> <Ordner PubSubClient/src>
#   arduino-cli compile --preprocess --fqbn esp32:esp32:esp32 firmware/WordClock16x16_WebUI > sketch.cpp
set -e
D=$(cd "$(dirname "$0")" && pwd)
g++ -std=gnu++2a -g -O1 -fsanitize=address,undefined -Wall -Wno-format-truncation -Wno-unused -Wno-comment \
  -DESP32 -I"$D/stubs" -I"$D/../firmware/WordClock16x16_WebUI" -I"$2" "$1" "$2/PubSubClient.cpp" "$D/sim.cpp" -o "$D/wordclock-sim"
