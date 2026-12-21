#!/bin/sh
# Linux-only developer preview of the UI (see preview.cpp)
set -e
cd "$(dirname "$0")/../.."
I=third_party/imgui
g++ -std=c++17 -O2 -I$I tools/preview/preview.cpp src/app.cpp src/ui.cpp src/xml.cpp src/cttable.cpp src/arabic.cpp src/codediff.cpp \
  $I/imgui.cpp $I/imgui_draw.cpp $I/imgui_tables.cpp $I/imgui_widgets.cpp -o /tmp/ctpreview
