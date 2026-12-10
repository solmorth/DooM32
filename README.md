# DooM32

A Doom-style game for the **Baofeng DM-32UV** radio: its own raycasting engine with
[Freedoom](https://freedoom.github.io/) graphics, loaded over the programming cable straight into RAM.
**Nothing is written to flash.** Switch the radio off and on, and it is a radio again.

## Play it from the browser

**https://doom32.ores.one** (Chrome, Edge or Brave with Web Serial, K1 programming cable)

1. Radio off, cable in. Press **Connect radio** and pick the serial port.
2. Switch the radio on and wait for the progress bar.
3. Pull the cable out (the plug mutes the speaker) and turn the radio 90° left.

## Controls

Radio held sideways, antenna to the left. The arrow keys work as a second set of movement keys.

| Key | Action |
|---|---|
| 6 / 4 | forward / back |
| 2 / 8 | turn left / right |
| 1 / 7 | strafe left / right |
| 5, green, SK1 | fire |
| 0 | next sound routing |
| `*` | flip picture and keys by 180° |
| `#` | slower, careful LCD writes |
| power knob off | quit |

## Build from source

Needs `csky-elf-gcc` (point `TC` at its prefix), Python 3 with `pyserial` and `Pillow`, `curl` and `unzip`.

    git submodule update --init
    make run PORT=/dev/ttyUSB0      # radio off, cable in; then switch it on

The Freedoom WAD is downloaded on the first build. `make test` checks the game and the loader without a radio.
The default CPU clock is 112 MHz; use `MHZ=84` if the game freezes.

## License

[MIT](LICENSE) © 2026 solmorth aka SP3LSN. In short: use, change and share it freely, also commercially, as long
as the copyright notice stays. No warranty: you load it at your own risk.

Parts from [RadioFoundry](https://github.com/RadioFoundry/RadioFoundry) are MIT licensed, the graphics in the built
binary are from Freedoom (modified BSD). See [NOTICE](NOTICE). Doom is a trademark of id Software; this project is
not affiliated with id Software, ZeniMax or Baofeng.
