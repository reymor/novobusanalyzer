# Novo Bus Analyzer: portable tree

This directory contains the cross-platform C++ implementation. The UI is a
Dear ImGui application (`imgui-app/`, SDL2 + OpenGL3). The legacy MFC
application under `../Sources/` is not part of this build. The Qt reference UI
has been retired.

## Tooling

Python is used only for test tooling (trace generation and parser oracles),
never by the application:

```bash
cd ..
uv venv .venv
uv pip install --python .venv/bin/python python-can cantools
```

## Configure, build, test

```bash
cd nba
cmake --preset linux-debug
cmake --build --preset linux-debug
ctest --preset linux-debug
```

Run the application:

```bash
./build/linux-debug/imgui-app/novo_bus_analyzer_imgui
```

Presets:

- `linux-debug` — Dear ImGui application, tests and tools
- `linux-release` — optimised build
- `linux-clang` — build with `clang++`
- `linux-core` — core and tests only, no UI
- `linux-prototype` — additionally builds the standalone ImGui trace prototype

## Features

- **docked workspace** (`Simulation Setup`, `Measurement Setup`, `Statistics`,
  `Trace`, `Notifications`, plus diagnostic/generator/graph tabs) with a
  resettable default layout;
- **startup splash** using the original `Splsh16.bmp` artwork;
- **application icon** from the project logo, used for the window/taskbar and
  the in-app menu bar and About dialog;
- **visual Simulation Setup**: draggable ECU/network nodes connected to the
  bus, matching the CANoe-style layout;
- **visual Measurement Setup**: draggable source/output nodes; double-click an
  output to open Statistics, Trace, Data, Notifications, Signal graph or
  logging;
- **CAN statistics**: total frames, unique IDs, FD/error counts, per-ID share;
- frame table with DBF interpretation, hex-ID filter, auto-scroll and
  **expandable message rows** showing decoded signals (raw, physical, unit,
  bit position);
- **CAN IG / transmit window** (`Transmit > CAN IG`): add database messages,
  periodic or manual triggers, per-signal raw/step/increment generator,
  physical values and a data-byte editor;
- **diagnostic console** (`Diagnostics > Diagnostic Console`): UDS/ISO-TP
  requests, built-in services, configurable IDs/timings, cycle requests and a
  request/response trace;
- signal graph for any message/signal (`View > Signal graph`);
- notification table with severity filter;
- database (`.dbf`), ASC/BLF trace and recent-trace menus;
- project save/load (`.nba`) covering database, trace/source, filter, speed
  and graph selection;
- replay play/pause, step, skip, stop and speed;
- SocketCAN connect/disconnect (`Bus` menu), including CAN FD;
- ASC/BLF logging, including CAN FD;
- layout, recent traces and replay speed persistence.

Command line options:

```
--trace <file>        load and replay an ASC/BLF trace
--database <file>     load a DBF database
--interface <name>    connect SocketCAN (can0, vcan0, ...)
--log <file>          start logging (ASC or BLF by extension)
--project <file>      load a saved project
--speed <x>           replay speed
--graph               open the signal graph
--expand              expand all database messages in the trace
--ig                  open the CAN IG window
--ig-message <n>      add database message n to the CAN IG
--ig-run              enable periodic sending for the last CAN IG message
--diag                open the diagnostic console
--diag-request <hex>  send a UDS request at startup
--no-splash           skip the startup splash
--screenshot <file>   save a BMP frame and exit
--frames <n>          render n frames before exiting
--duration <s>        run for s seconds and print average FPS
--no-vsync            disable vsync (benchmarking)
```

## Layout

| Path | Purpose |
|---|---|
| `core/protocol` | Portable protocol definitions (`ICluster`, `IFrame`, ...) |
| `core/include/nba/bus` | CAN frame, driver and frame-source interfaces |
| `core/include/nba/db` | Database model and DBF parser |
| `core/include/nba/io` | ASC/BLF readers and writers |
| `core/include/nba/filter` | CAN identifier filter |
| `core/include/nba/replay` | Paced replay engine |
| `core/include/nba/trace` | Thread-safe frame store |
| `core/include/nba/project` | Project file serializer |
| `core/include/nba/platform` | Portable support (`DynamicLibrary`, export macros) |
| `drivers/simulation` | In-process CAN bus for tests and UI development |
| `drivers/socketcan` | Linux SocketCAN driver (PCAN via `can0`, `vcan0`) |
| `imgui-app` | Application UI and file browser |
| `tools/can_probe` | Command line CAN probe |
| `tools/frame_bench` | Frame-store throughput benchmark |
| `third_party/imgui` | Vendored Dear ImGui v1.93.1 |
| `prototypes/imgui_trace` | Standalone ImGui trace prototype |
| `tests` | C++ tests and test tooling |

## Logging and filtering
Logs are written as Vector ASCII (`.asc`) or Vector binary (`.blf`), chosen by
the file extension. Both formats support classic CAN and CAN FD. The filter can
keep or drop identifier ranges and can optionally also apply to logging.

## CAN IG / transmit

Open `Transmit > CAN IG`, load a database and add a message. Each row has a
send toggle, Manual/Periodic trigger, period and the message identity. The
selected message shows its signals with raw value, step, generator mode,
physical value, unit and bit position, plus a raw data editor.

Periodic sending uses the active SocketCAN or simulation driver; replay has no
transmit path. Quick check on the virtual bus:

```bash
./build/linux-debug/imgui-app/novo_bus_analyzer_imgui \
  --interface vcan0 \
  --database ../Examples/TestAutomation/CAN_Database.dbf \
  --ig --ig-message 0 --ig-run
```

`--ig-run` enables the last added message with a 100 ms period and increments
the first signal's raw value on every send.

## Diagnostics (UDS)

`Diagnostics > Diagnostic Console` is a UDS client over ISO-TP:

- request/response CAN IDs, P2 timeout, STmin, block size, 29-bit IDs and
  tester-present;
- built-in services: diagnostic session, ECU reset, read/write DID, routine
  control, security access and tester present;
- editable request bytes, per-item cycle time, response value and a
  request/response trace;
- ISO-TP single and multi-frame transfers, flow control, `0x78` response
  pending and NRC descriptions.

`--diag` opens the console; `--diag-request "22 F1 90"` sends a request at
startup. A small test responder is provided in `tests/data/uds_responder.py`:

```bash
# terminal 1
../.venv/bin/python tests/data/uds_responder.py

# terminal 2
./build/linux-debug/imgui-app/novo_bus_analyzer_imgui \
  --interface vcan0 \
  --database ../Examples/TestAutomation/CAN_Database.dbf \
  --diag --diag-request "22 F1 90"
```

The responder answers session control, tester present, read/write DID,
routine control and security access on `0x7E0` / `0x7E8`. The VIN read returns
a 17-byte ASCII value over ISO-TP multi-frame.

## Test traces

`tests/data/generate_traces.py` writes a deterministic 606-frame CAN trace as
both ASC and BLF. The C++ `blf_reader` test reads both and compares them frame
by frame.

```bash
../.venv/bin/python tests/data/generate_traces.py
```

## vcan end to end

Create the virtual bus once per boot (needs root):

```bash
sudo modprobe vcan
sudo ip link add dev vcan0 type vcan
sudo ip link set up vcan0
```

Receive in one terminal:

```bash
./build/linux-debug/tools/can_probe/can_probe recv vcan0 10
```

The `vcan_loopback` CTest does the same automatically when `vcan0` exists and
is skipped otherwise. Send the generated trace from another terminal:

```bash
../.venv/bin/python tests/data/generate_traces.py --send vcan0
```

Send a single frame, or a CAN FD frame:

```bash
./build/linux-debug/tools/can_probe/can_probe send vcan0 123 1122334455667788
./build/linux-debug/tools/can_probe/can_probe send can0 456 000102030405060708090A0B0C0D0E0F --fd --brs
```

The physical PCAN adapter is exposed as `can0` by the `peak_usb` kernel module:

```bash
sudo ip link set can0 up type can bitrate 500000
```

## Benchmark

```bash
./build/linux-debug/tools/frame_bench/frame_bench 100000 \
  ../Examples/TestAutomation/CAN_Database.dbf
```

It reports frame-store append and lazy formatting throughput; signal decoding
is included when a DBF is supplied.

## Layout

The default docking layout is built on first run and then persisted in
`imgui.ini`:

- left: Simulation Setup (top), Statistics (bottom);
- right: Measurement Setup (top), Trace/Notifications/Diagnostics/CAN IG/Signal
  graph as tabs (bottom).

Use `Layout > Reset layout` to rebuild it. Windows can be closed from their
title bar and reopened from the `Layout` menu.

## Dear ImGui prototype

The standalone prototype remains available for rendering experiments:

```bash
cmake --preset linux-prototype
cmake --build --preset linux-prototype
./build/linux-prototype/prototypes/imgui_trace/imgui_trace \
  --trace tests/data/can_trace.asc
```

Options: `--stress N`, `--no-vsync --duration S`, `--filter <hex>`,
`--screenshot <file.bmp>`.
