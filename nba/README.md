# Novo Bus Analyzer: portable tree

This directory contains the cross-platform application. The primary UI is the
**Dear ImGui application** under `imgui-app/`. The Qt application under `ui/`
is kept as a reference until the ImGui app reaches parity, and the legacy MFC
application under `../Sources/` is not part of this build.

## Tooling (project-local)

Everything is installed inside the repository and is git-ignored:

- `.venv/`: Python tools (`python-can`, `cantools`, `aqtinstall`)
- `.deps/qt/6.12.1/gcc_64`: Qt 6.12.1

From the repository root:

```bash
uv venv .venv
uv pip install --python .venv/bin/python python-can cantools aqtinstall
.venv/bin/python -m aqt install-qt linux desktop 6.12.1 linux_gcc_64 -O .deps/qt
```

## Configure, build, test

```bash
cd nba
cmake --preset linux-debug
cmake --build --preset linux-debug
ctest --preset linux-debug
```

## Dear ImGui application

The product UI is the Dear ImGui application (SDL2 + OpenGL3). It shares the
portable core, drivers, readers, replay and logging with the Qt reference app.

```bash
cd nba
cmake --preset linux-imgui-app
cmake --build --preset linux-imgui-app
./build/linux-imgui-app/imgui-app/novo_bus_analyzer_imgui
```

It provides:

- frame table with DBF interpretation, hex ID filter and auto-scroll;
- signal graph for any message/signal in the loaded database (`View > Signal graph`);
- notification table with severity filter;
- database, ASC/BLF trace and recent-trace menus;
- project save/load (`File > Save/Load project`, `.nba`) covering database, trace/source, filter, speed and graph selection;
- replay play/pause, step, skip, stop and speed;
- SocketCAN connect/disconnect (`Bus` menu);
- ASC/BLF logging (`File` menu);
- layout/recent/speed persistence via its own config file and `imgui.ini`.

Command line options: `--trace`, `--database`, `--interface`, `--log`,
`--project`, `--speed`, `--graph`, `--screenshot`, `--frames`, `--duration`,
`--no-vsync`.

The Qt application remains available for reference:

```bash
cmake --build --preset linux-debug
./build/linux-debug/ui/novo_bus_analyzer
```

Other presets:

- `linux-imgui-app`: Dear ImGui application without Qt
- `linux-imgui`: Qt reference + ImGui app + ImGui prototype
- `linux-release`: optimised build
- `linux-core`: no UI, core and tests only
- `linux-clang`: build with `clang++`

## Layout

| Path | Purpose |
|---|---|
| `core/protocol` | Portable protocol definitions (`ICluster`, `IFrame`, ...) |
| `core/include/nba/bus` | Portable CAN frame and driver interfaces |
| `core/include/nba/platform` | Portable support (`DynamicLibrary`, export macros) |
| `drivers/simulation` | In-process CAN bus for tests and UI development |
| `drivers/socketcan` | Linux SocketCAN driver (PCAN via `can0`, `vcan0`) |
| `uimodels` | Qt table models used by the Qt reference app |
| `ui` | Qt reference application |
| `imgui-app` | Primary Dear ImGui application |
| `tools/can_probe` | Command line CAN probe |
| `tools/frame_bench` | Frame-model throughput benchmark |
| `third_party/imgui` | Vendored Dear ImGui v1.93.1 (optional prototype only) |
| `prototypes/imgui_trace` | Dear ImGui trace-view prototype (SDL2/OpenGL3) |
| `tests` | C++ tests and test tooling |

## Running the Qt shell

```bash
nba/build/linux-debug/ui/novo_bus_analyzer
```

The shell starts a simulation bus and adds a frame every 500 ms. Use
`Simulation > Send test frame` to add a frame manually.

Load a database and replay a trace from the command line:

```bash
nba/build/linux-debug/ui/novo_bus_analyzer \
  --database ../Examples/TestAutomation/CAN_Database.dbf \
  --trace tests/data/can_trace.asc
```

Record a replay to a log (ASC or BLF, by extension):

```bash
nba/build/linux-debug/ui/novo_bus_analyzer \
  --trace tests/data/can_trace.asc --log /tmp/replay.blf
```

Replay faster or slower with `--speed`, or from the `Replay` menu:

```bash
nba/build/linux-debug/ui/novo_bus_analyzer \
  --trace tests/data/can_trace.blf --speed 4
```

The `Replay` menu also has pause/resume (`Ctrl+Space`), step
(`Ctrl+Right`) and skip (`Ctrl+Left`).

Window layout, last directory, replay speed and the last five traces are
persisted with `QSettings` (`~/.config/...` on Linux, the registry on
Windows). The last traces are available under `File > Open recent trace`.

The notification dock has a level selector (all / warnings and errors / errors
only).

The same actions are available from the `File` menu. Replayed frames are
interpreted through the loaded database: the message name appears in the
`Name` column and decoded signal values in the `Signals` column.

Connect to SocketCAN (physical `can0` or virtual `vcan0`) from the `Bus`
menu, or from the command line:

```bash
nba/build/linux-debug/ui/novo_bus_analyzer --interface vcan0
```

Frames received on the interface appear in the same view and are interpreted
with the loaded database.

Logging and filtering are in the `Logging` and `View` menus. Logs are written
as Vector ASCII (`.asc`) or Vector binary (`.blf`), chosen by the file
extension. The filter can keep or drop identifier ranges and can optionally
also apply to logging.

## Dear ImGui prototype

The trace view is also prototyped with Dear ImGui (vendored v1.93.1, SDL2 +
OpenGL3). It is optional and not part of the shipping application:

```bash
cmake --preset linux-imgui
cmake --build --preset linux-imgui
./build/linux-imgui/prototypes/imgui_trace/imgui_trace \
  --trace tests/data/can_trace.asc
```

Useful options:

- `--stress N` duplicates the trace to N frames for rendering tests.
- `--no-vsync --duration S` prints the average FPS.
- `--filter <hex>` filters by identifier.
- `--screenshot <file.bmp>` saves a frame and exits.

Measured on this machine with 200k frames and vsync off: **~3,100 FPS**. The
prototype exists to compare immediate-mode rendering with the Qt model/view
implementation before choosing the trace backend.

## Benchmark

```bash
nba/build/linux-debug/tools/frame_bench/frame_bench 100000 \
  ../Examples/TestAutomation/CAN_Database.dbf
```

It reports append and formatting throughput. On this machine (GCC 13,
Release-like run of the debug build) it measures roughly 7 million frames/s
appended and 2 million cells/s formatted. The Qt view only formats visible
rows, so the effective display cost is far lower.

Headless checks used by CTest:

```bash
QT_QPA_PLATFORM=offscreen nba/build/linux-debug/ui/novo_bus_analyzer --self-test
QT_QPA_PLATFORM=offscreen nba/build/linux-debug/ui/novo_bus_analyzer --frames 3
```

## Test traces

`tests/data/generate_traces.py` writes a deterministic CAN trace as both
Vector ASCII (`.asc`) and Vector Binary Logging (`.blf`). It is test tooling
only; the application remains C++.

```bash
.venv/bin/python nba/tests/data/generate_traces.py
```

The script writes the same frame sequence to both files. The C++ `blf_reader`
test reads both and compares them frame by frame.

## vcan end to end

Create the virtual bus once per boot (needs root):

```bash
sudo modprobe vcan
sudo ip link add dev vcan0 type vcan
sudo ip link set up vcan0
```

Receive in one terminal:

```bash
nba/build/linux-debug/tools/can_probe/can_probe recv vcan0 10
```

The `vcan_loopback` CTest does the same automatically when `vcan0` exists and
is skipped otherwise.

Send the generated trace from another terminal:

```bash
.venv/bin/python nba/tests/data/generate_traces.py --send vcan0
```

Send a single frame:

```bash
nba/build/linux-debug/tools/can_probe/can_probe send vcan0 123 1122334455667788
```

CAN FD is supported on SocketCAN, in ASC and in BLF logs:

```bash
nba/build/linux-debug/tools/can_probe/can_probe send can0 456 000102030405060708090A0B0C0D0E0F --fd --brs
```

ASC logs use the `CANFD` line format; BLF uses CAN FD objects. Both are read
back by the corresponding reader.

The physical PCAN adapter is exposed as `can0` by the `peak_usb` kernel
module. Bring it up with the bitrate of the network under test:

```bash
sudo ip link set can0 up type can bitrate 500000
```
