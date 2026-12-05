Dear ImGui v1.92.9b (https://github.com/ocornut/imgui, tag v1.92.9b), MIT
licensed (LICENSE.txt), for the installer (src/ui/wizard.cpp). Only the
core and the six backends the installer uses are vendored, unchanged:
win32 + dx12 (src/ui/ui_win.cpp), osx + metal (src/ui/ui_mac.mm) and
sdl3 + sdlrenderer3 (src/ui/ui_linux.cpp).
