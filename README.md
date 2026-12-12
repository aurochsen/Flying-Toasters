# Flying Toasters

A flying toasters screensaver with original artwork so don't sue me. Runs in a browser (`index.html`), as a Windows `.scr` (`windows/`) and as a macOS `.saver` (`mac/`).

Settings: speed, number of toasters, wing flapping, toast doneness (light to burnt), background, the flight pattern (classic diagonal or random directions) and the amount of rain and lightning in the storm (0 turns each off).

## Backgrounds

| Black | Night sky |
| --- | --- |
| ![Black](screenshots/black.png) | ![Night sky](screenshots/night-sky.png) |

| Blue sky | Thunderstorm |
| --- | --- |
| ![Blue sky](screenshots/blue-sky.png) | ![Thunderstorm](screenshots/thunderstorm.png) |

| Classic 1980s (1-bit black and white) | Snow |
| --- | --- |
| ![Classic](screenshots/classic.png) | ![Snow](screenshots/snow.png) |

| Fog |
| --- |
| ![Fog](screenshots/fog.png) |

## Browser keys

`B` background, `P` flight pattern, `T` toast slices per toaster, `R` rain or snow amount, `L` lightning amount, `F` or double-click fullscreen.

## Install

- **Windows:** run `windows/FlyingToastersSetup.exe` (one-click installer with an uninstaller), or use `windows/FlyingToasters.scr` directly.
- **macOS:** build with `mac/build.sh`, or download the `FlyingToasters-saver` artifact from the latest run of the *macOS screensaver* workflow under Actions. The workflow builds the saver on a Mac runner and runs a smoke test that renders every background.
