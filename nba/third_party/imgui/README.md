# Dear ImGui

Vendored copy of Dear ImGui **v1.93.1** (MIT license), used only by the
optional trace-view prototype under `nba/prototypes/imgui_trace`.

Source: https://github.com/ocornut/imgui/tree/v1.93.1

Only the core sources and the SDL2/OpenGL3 backends are included. The
licence text is in `LICENSE.txt`.

The prototype is not part of the normal build. Enable it with:

```bash
cmake --preset linux-imgui
cmake --build --preset linux-imgui
```
