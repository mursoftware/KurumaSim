# KurumaSim
KurumaSim is Light Weight Driving Simulator.
![2023-12-10](https://github.com/mursoftware/KurumaSim/assets/135035096/ce447147-ea26-40a2-ab85-3aedffcbab7f)


https://github.com/mursoftware/KurumaSim/assets/135035096/17aec63a-1d88-4e7d-84e4-b80cfb14bb9b



## System Requirement
- Windows 10, 11
- DirectX 12
- Intel UHD

## Download
KurumaSim v0.1.5 [Download](https://github.com/mursoftware/KurumaSim/releases/download/v0.1.5/KurumaSim_0_1_5.zip)

## Installation
1. Download the .zip
2. Unzip the .zip
2. Run KurumaSimulator.exe

## Controls
| Input | Action |
| --- | --- |
| Enter | Next Sceen |
| F3 | Replay |
| F5 | Toggle AutoPlay |
| F7 | Toggle Racing Line |
| F11 | Toggle Full Screen |
| F1 | Toggle Debug Window |

### GamePad
| Input | Action |
| --- | --- |
| RStickUp or RT | Throttle |
| RStickDown or LT | Brake |
| LStick | Steering |
| RB or A | ShiftUp |
| LB or B | ShiftDown |
| D-Pad Up/Down | ChangeCamera |

### Keyboard
| Input | Action |
| --- | --- |
| ArrawUp | Throttle |
| ArrawDown | Brake |
| ArrawLeft/Right | Steering |
| X | ShiftUp |
| Z | ShiftDown |
| W/S | ChangeCamera |

## Development CLI

### AutoPlay telemetry

Run the built executable from the project root in PowerShell with `TSUKUBA = 1` in `Setting.ini`. Use `python Tools/kuruma.py build --config Release` for faster telemetry runs. This starts a fresh AutoPlay run with the game's 600 Hz vehicle physics. The window stays hidden and drawing is skipped. DirectX initializes, and CLI telemetry does not start car audio.

```powershell
$log = "drive-$(Get-Date -Format yyyyMMdd-HHmmss).csv"
$run = Start-Process .\.codex-debug\KurumaSimulator.exe -ArgumentList "--telemetry $log --seconds 145 --hz 60" -Wait -PassThru
if ($run.ExitCode) { throw "Telemetry failed ($($run.ExitCode))" }
.\Tools\Measure-Telemetry.ps1 $log -From 1700 -To 1999 | Format-Table
```

Use a new filename in an existing directory. `--seconds` accepts 1–3600 whole simulation seconds (default 75). `--hz` must divide 600 evenly (default 60). Exit codes are 2 for invalid options or capture conflicts, 3 for a missing Tsukuba line, 4 for an existing or inaccessible file and 5 for a write failure.

Each row contains the state after a physics step and the driving commands for that step. Positions and velocities use world coordinates. Positive lateral error is right of the line. Steering angles are measured at the steering wheel. Station 0 marks the start of the 2045-point lap. Lap 0 is the approach to the timing line.

Omit `-From` and `-To` to summarize the whole track. The example selects the final corner. Steering travel sums absolute steering angle changes in degrees. Compare runs at the same sample rate. Lap time stays blank until the next crossing.

### Python helper

`Tools/kuruma.py` is a development-only helper. It is a standalone Python script and is not included in the Visual Studio project or the game build.

```powershell
python Tools/kuruma.py doctor
python Tools/kuruma.py dev
python Tools/kuruma.py check-track
```

`dev` builds and launches the Debug x64 game. `build --config Release` creates an optimized executable for telemetry runs. The executable is written to `.codex-debug/`, which is ignored by Git. `check-track` runs the existing Tsukuba asset checker and requires its Python packages and Microsoft's `texconv` tool. Run `python Tools/kuruma.py --help` for all commands.


## Capture and compare Tsukuba views

Use Windows with DirectX 12, Pillow (`python -m pip install Pillow`) and
`TSUKUBA = 1` in Setting.ini. Build once after changing the renderer.

```powershell
python Tools/kuruma.py build
python Tools/kuruma.py render --view 1 --output shots/grid.png
python Tools/kuruma.py render --view 1 --output shots/current.png --reference shots/grid.png
python Tools/kuruma.py compare shots/current.png reference.jpg --dir shots/video
```

Views 1–8 follow the F6 camera sequence. The hidden simulator freezes the
scene, captures frame 32 without UI at the configured back-buffer size and
exits. The default output is `.codex-debug/render.png`.

Comparison writes `comparison.png` (reference left, render right) and
`difference.png` (absolute RGB differences) beside the render or in the
specified comparison directory. Repeated runs replace those files.
The reference is scaled and center-cropped to fill the render. The printed
mean absolute error ranges from 0 to 255. Use matching views and settings
for regression checks. Video frames with different camera angles or overlays
are useful for visual comparison but can produce large errors.

## License
KurumaSim is licensed under the MIT License, see [LICENSE](LICENSE) for more information.
