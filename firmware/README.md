# Curtain motor controller (board cm v0.1): basic firmware

A Matter window covering over Wi-Fi for the curtain motor controller board: open, close, stop, go to a position, and swap
direction. Nothing else: no web page, no network update, no remote.

State: this copy BUILDS but HAS NOT BEEN RUN ON A BOARD. It was cut down from the full firmware, which runs on two boards.
The motor, position, stall and supply code is the same code with the automatic end search and the move trace taken out.
The swap-direction handling through Matter and the USB console are new here and untested.

## Hardware
ESP32-S3-WROOM-1-N16R2, DRV8874 H-bridge (PWM on EN, direction on PH), two hall sensors (quadrature), HUSB238 USB-C PD chip
(20 V), button and LED on the cap edge. Pins are in `main/board.h`.

## Build and flash
ESP-IDF v5.3 and esp-matter, both environments exported:

    idf.py set-target esp32s3
    idf.py build
    idf.py -p <port> flash monitor

## Pairing
The board is open for Matter pairing when it is not paired (LED blinks slowly). It uses the Matter test credentials of
esp-matter (test pairing code 3497-011-2332), so controllers show it as an uncertified device. Pairing gives it the Wi-Fi network.
Hold the button for 10 s to remove the pairing and the network.

## Setting the ends (USB console)
The firmware needs to know where closed and open are. Over the USB console:

    jog -100      move 100 hall counts towards closed (repeat until the curtain is closed, just before the stop)
    closed        this position is 0 %
    jog 100       move towards open (repeat until open, just before the stop)
    open          this position is 100 %

If "jog" stops with "position counts backwards", set `invert_hall` to 1. If negative jogs open the curtain, set both
`invert_dir` and `invert_hall` to 1. `show` lists every setting, `set <name> <value>` changes one, `status` shows the state.

## Swap direction over Matter
Bit 0 of the window covering `Mode` attribute (MotorDirectionReversed) swaps what open and close mean. The same switch is the
setting `reversed` (`set reversed 1` over USB), and the two are kept equal. It applies to Matter, the cap button, the wall-switch
pads and `go`; `jog`, `closed` and `open` always work in motor counts. Not every controller app offers a way to write this attribute.

## Safety behaviour
- The motor runs only when the supply is at least `min_volts` (18 V), so it needs a USB-C PD charger offering 20 V.
- A move ends on: target reached, current above `stall_ma` for `stall_ms`, no hall counts for `hall_timeout_ms`, driver fault,
  `max_run_s`, or a stop command.

## Files
| File | What |
|---|---|
| `main/main.c` | start-up, LED, button, wall-switch pads, USB console |
| `main/matter_ctl.cpp` | Matter window covering |
| `main/motor.c` | motor drive, position, stall checks |
| `main/power.c` | supply check (PD chip and measured voltage) |
| `main/settings.h` | every tunable, with defaults and descriptions |
| `partitions.csv` | flash layout (16 MB) |
