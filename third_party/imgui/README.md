Dear ImGui v1.92.9b (https://github.com/ocornut/imgui, tag v1.92.9b), MIT
licensed (LICENSE.txt), for the installer (src/ui/wizard.cpp) and the
launcher (src/ui/launcher.cpp). Only the core and the backends in use are
vendored, unchanged: win32 + dx12 (src/ui/ui_win.cpp), osx + metal
(src/ui/ui_mac.mm), sdl2 + sdlrenderer2 (src/ui/ui_linux.cpp) and vulkan
(src/ui/ui_console.cpp, a games console).
