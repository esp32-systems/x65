# What was tried

26th December 2026. Nobody has listened to it since it was put in this form, or played it with a real gamepad.

## The tests

`python3 source/tests/x65/run.py` : none is wrong. `development/tests.md` says what they check. The processor passes all 157,011 of Tom Harte's tests, and the SGU-1 its own 34.

## Programs, on the PC

All 49 that were found were started, and pictures of them were looked at. They were started by a script that pressed some buttons, and not played.

| | |
| --- | --- |
| The 10 games | All start. Those that the script's buttons reached were in a game : Bruce Lee, Lasermania, Robbo, Street Cleaners, Giana Sisters |
| 6 HAM pictures | Right. They were streaked until it was found that the manual describes them wrongly (`development/sources.md`) |
| The other modes' examples | Right |
| Programs from before November 2025 | 8 show nothing until the old display chip is chosen, and are right then : 4BB, Monty on the Run, the raster bars and the sprites among them |
| Wozmon and SMON | They answer on the serial port |
| `opl`, `pwm_samples`, `gpio`, `multibank` | They run, and show nothing. The first two need chips that aren't here |

In an earlier form, before it was put in this one, the pictures of Sokoban, Street Cleaners, Whack, Lasermania and Seaquest were the same to the pixel as the X65's own emulator's.

## On the board

At full speed, 60 frames a second. Fourteen programs were run, and pictures of them looked at.

| | Core 0, before the drawing was made quicker | Core 1 : drawing | Core 1 : the SGU-1 |
| --- | --- | --- | --- |
| Boom65 | All of it. All of its pictures are drawn since | 11% | 9% |
| Lasermania | 83% to 98% | 15% | 9% |
| Robbo | 67% | 14% | 11% |

- Bruce Lee's title is HAM, and the most work found. It keeps to full speed, and 29 of its 60 pictures are drawn. In the game all are.
- The menu, the debugger and the settings were seen.
