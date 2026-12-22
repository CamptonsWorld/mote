#!/bin/sh
set -e; cd "$(dirname "$0")"; Z="python3 -m ziglang"
(cd src && $Z rc /:no-preprocess app.rc app.res >/dev/null)
$Z c++ -target x86_64-windows-gnu -std=c++20 -Oz -fms-extensions -Wall -Wno-missing-braces -Wno-unused-parameter -s -municode -Wl,--subsystem,windows src/main.cpp src/app.res -o MoteSetup.exe \
 -ld2d1 -ldwrite -ld3d11 -ldxgi -ldcomp -ldwmapi -loleacc -loleaut32 -lole32 -lshell32 -lshcore -lgdi32 -luser32 -lcomctl32 -ladvapi32 -luuid
