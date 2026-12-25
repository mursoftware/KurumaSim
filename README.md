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

### Automatic transmission

Press F1 and select **Automatic transmission (AT)** in CarDebug to switch between the 8-speed AT and the existing 6-speed MT. In AT, shifting is automatic. At a standstill, ShiftDown selects N then R, and ShiftUp selects N then D.

The AT ratios and converter parameters are in `Asset/Car/DB06/data.ini`. Converter parameters are simulation estimates and can be adjusted in CarDebug or the INI file. The SPORT shift schedule in `Src/SportShift.h` holds gears after a lift and through corners, downshifts during braking, and allows kickdown. Its thresholds are simulation estimates.

For an automated telemetry run, add `--transmission at` to the existing `--telemetry` arguments. The default is `mt`.

## License
KurumaSim is licensed under the MIT License, see [LICENSE](LICENSE) for more information.
