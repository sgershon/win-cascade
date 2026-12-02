# win-cascade
The "Cascade windows" menu option was removed in Win11.  
This tool cascades windows (fixed windows size), supports multiple monitors.

Each monitor cascades on its own, and positions use the work area (the taskbar is excluded).

## Build
Requires Visual Studio 2022 with the C++ workload.

1. Open "x64 Native Tools Command Prompt for VS 2022" and `cd` to this folder.
2. Run:  
   `cl /EHsc /nologo /Fe:cascade.exe cascade.cpp user32.lib`
3. This creates `cascade.exe` and `cascade.obj` in the folder. Delete `cascade.obj` if you don't need it.
4. Copy `cascade.ini` next to `cascade.exe` if it isn't already there.

## Configuration
`cascade.ini` must be next to `cascade.exe`:
- `[skip]`: window titles to leave alone, one per line
- `[settings]`: `offset=` is the pixel gap between cascaded windows (default 30)

## Instructions
`cascade.exe`  
`cascade.exe debug`  

`debug` prints config, monitor, window, and summary details to the console. Every run appends to `cascade_log.txt`.

Windows that run as Administrator only move when `cascade.exe` is also run elevated.
