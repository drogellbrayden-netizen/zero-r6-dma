# zero-r6 — R6S DMA External Cheat

External cheat for Rainbow Six Siege using DMA hardware (FPGA).  
No kernel driver. No WriteProcessMemory. Read-only DMA + serial HID mouse.

---

## Requirements

| Requirement | Notes |
|---|---|
| DMA card | PCIe FPGA device (e.g. 75T, 35T, Squirrel) |
| Firmware | Loaded and green-status in device manager |
| OS | Windows 10/11 x64 |
| IDE | Visual Studio 2022 (v143 toolset) |
| SDK | Windows 10/11 SDK, DirectX 11 headers |
| Mouse device | KmBox B Pro **or** Makcu (serial HID over COM) |

---

## Dependencies

| Library | Location | Notes |
|---|---|---|
| MemProcFS | `dependencies/dmalib/` | `vmm.dll`, `leechcore.dll`, `FTD3XX.dll`, `vmmdll.h` |
| ImGui | `dependencies/imgui/` | Docking branch recommended |
| DirectX 11 | Windows SDK | Linked via `#pragma comment(lib, ...)` |
| nlohmann/json | `dependencies/json/` | Header-only, `json.hpp` |

Place `vmm.dll`, `leechcore.dll`, and `FTD3XX.dll` **next to the built exe** at runtime.

---

## Build

1. Open `zero-r6.sln` in Visual Studio 2022  
2. Select **Release | x64**  
3. Build → `x64/Release/zero-r6.exe`

CMake alternative:
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -A x64
cmake --build build --config Release
```

---

## Setup

1. Load FPGA firmware (PCILeech or equivalent)
2. Start R6S in a custom game or live match
3. Run `zero-r6.exe` **as Administrator**
4. The console window shows init status
5. Press **INSERT** to open/close the menu

---

## Menu Reference

### Visuals tab
| Control | Description |
|---|---|
| Enable Visuals | Master toggle |
| Box ESP | 3D wireframe or filled bounding box |
| Skeleton | 13-segment bone lines |
| Head Dot | Filled circle on head bone |
| Health Bar | Green→red gradient left of box |
| Snap Lines | Lines from screen bottom to actor feet |
| Chams | Translucent fill on player bounds |
| Operator Name | Operator display name above box |
| Distance | Metres to target above box |
| Weapon | Current weapon name |
| Defuser ESP | Coloured dot on planted defuser |
| Max Distance | Cull actors beyond N metres |
| Show Teammates | Render friendly actors |

Each feature has an independent **visible** colour and **non-visible** colour picker.

### Aimbot tab
| Control | Description |
|---|---|
| Enable Aimbot | Master toggle |
| Target Bone | Head / Neck / Chest / **Closest Bone** |
| FOV | Aim activation radius in degrees |
| Smooth | Higher = slower, more human-like |
| Speed X/Y | Per-axis multiplier |
| Visible Only | Skip actors not lit (outlined) |
| Team Check | Skip teammates |
| Toggle Mode | Hold vs toggle on aimkey |
| Port | Serial port of KmBox/Makcu (e.g. COM3) |
| Baud Rate | Default 115200 |

Aimkey default: **RMB (VK_RBUTTON = 0x02)**  
Change `aimkey` in `zero_r6.json` to any VK code.

### Gadgets tab

26 gadget types, each with:
- Enable toggle  
- Colour picker  
- Max distance slider (metres)

---

## Offset Update Guide

After a R6S patch the GameManager decryption (XOR key + ROL bits) often changes.  
`sigscan.hpp` auto-discovers these at startup. If sigscan fails:

1. Launch R6S with BattlEye disabled: `RainbowSix.exe /belaunch -be`
2. Use DMA Cheat Engine to scan for a known value (round timer, Z-coordinate)
3. Find what accesses the address → trace assembly back to GameManager load
4. Look for the pattern:
   ```asm
   mov rax, [RainbowSix.exe + XXXXXXXX]  ; GAMEMANAGER_STATIC
   xor rax, YYYYYYYYYYYYYYYY              ; XOR key
   rol rax, ZZ                            ; ROL bits
   ```
5. Update `offsets::GAMEMANAGER_STATIC`, `decryption::g_xor_key`, `decryption::g_rol_bits`

Bone offsets (`ACTOR_BONE_BASE`, `BONE_NODE_STRIDE`) and camera offsets  
(`CAM_MATRIX`, `CAM_RESOLUTION`, `CAM_POSITION`) are historically stable and  
rarely need updating between seasons. Verify after major patches.

---

## Config

Saved to `zero_r6.json` in the exe directory.  
Use **Save Config** / **Load Config** buttons in the menu, or the file is auto-saved on clean exit.

---

## Architecture

```
main.cpp
  ├── MemProcFS init (vmm.dll FPGA)
  ├── sigscan.hpp    — IDA-pattern auto-discovery of decryption constants
  ├── cache.hpp      — 60 Hz scatter-read entity + gadget walker (background thread)
  ├── overlay.cpp    — DX11 transparent overlay (Discord window piggyback or own HWND)
  │     ├── esp.hpp  — box / skeleton / head / health / snap / labels / gadgets
  │     ├── aimbot.hpp — closest-bone, smooth move → KmBox/Makcu serial
  │     └── menu.hpp   — ImGui tabbed UI (INSERT toggle)
  └── config.hpp     — nlohmann/json save/load
```

---

## Disclaimer

For educational purposes and use in BattlEye-disabled private lobbies only.
