# Troubleshooting Lumiose Native

What to do when Pokémon Legends: Z-A doesn't start, looks wrong or runs badly on your phone. Written for Lumiose Native **0.8**.

Lumiose Native's issue page is closed, so this page is the main help. Work through **First steps** before anything else, then find your phone's graphics chip below.

## Which graphics chip does my phone have?

What matters most is the **GPU**, not the phone's brand. Look up your phone's processor:

| Processor | GPU | Section |
| --- | --- | --- |
| Qualcomm Snapdragon | Adreno | [Adreno](#adreno-snapdragon) |
| MediaTek Dimensity / Helio, Google Tensor G1–G4, Samsung Exynos 1380 / 1330 and older | Mali or Immortalis | [Mali](#mali-mediatek-dimensity--helio-google-tensor-g1g4-older-exynos) |
| Samsung Exynos 2200, 2400, 1480, 1580 and newer | Xclipse | [Xclipse](#xclipse-samsung-exynos) |
| Some MediaTek Dimensity (7060 and others), Google Tensor G5 | PowerVR | [PowerVR](#powervr-some-dimensity-google-tensor-g5) |

In the game, ☰ → Display → **Performance overlay** shows your GPU's name at the top of the screen.

## First steps (every phone)

1. **Restart the game:** ☰ → System → **Restart the game**. Settings marked "next start" only apply after this.
2. **Graphics on Auto:** ☰ → Performance → Graphics → **Auto**. Auto rates your phone and picks settings to match.
3. **Turn mods off:** ☰ → Mods. If the game crashes with mods on, they are turned off at the next start, but turn them off yourself while you look for a problem.
4. **Free memory:** close other apps, especially games and browsers. 8 GB of RAM or more is best.
5. **Battery saver off:** Android's battery saver slows the phone down.
6. **Keep the app up to date:** ☰ → About → Updates. It only installs the official build.
7. **Use the phone's own graphics driver first.** Change it only when a section below says so.

## Setup problems

| Problem | What to try |
| --- | --- |
| Setup says the version is wrong | The app runs version **2.0.2** only. The base 1.0.0 is not supported. Choose the base game and the 2.0.2 update file together (or a dump that already includes the update). |
| Not enough space | Setup needs room for the unpacked game, about as much as your files, plus the shaders. Free some space, or delete files you copied into the app. |
| Setup is very slow | Normal on many phones: shaders are prepared once, before you play. Keep the phone plugged in with the setup screen open. Don't switch apps for long. |
| Setup stopped part-way | Open the app and run setup again. Your saves are kept. |
| "Unofficial build" | You installed an APK from somewhere else. Official releases come only from this repository's Releases page and are signed with `a5f49b44…`. |

## Performance settings

All under ☰ → Performance.

| Setting | When to change it |
| --- | --- |
| Graphics | Start with **Auto**; try **Low** if the game is slow or hot. |
| Shadows | **Low** has softer shadow edges and is lighter on the GPU. From the next start. |
| Frame rate | **30** is the default and the steadiest. **60** is experimental: when the phone can't keep up, the game runs in slow motion. **Dynamic** stays at 30 in this game. |
| Textures | **Half** uses less memory. Try it if the game closes. |

Turn on ☰ → Display → **Performance overlay** to see the frame rate, temperature, GPU and free memory while you change settings.

## By phone type

### Adreno (Snapdragon)

Adreno is the best-supported GPU.

| Problem | What to try |
| --- | --- |
| Anything on a phone other than Adreno 830 | Only the Galaxy S25+ (Adreno 830) has run this game. On other Snapdragon phones, try the **Turnip** driver if the game closes at start. |

### Mali (MediaTek Dimensity / Helio, Google Tensor G1–G4, older Exynos)

Arm's own Mali driver causes most Mali problems. The **PanVK** driver is the usual fix. Drivers are downloaded separately and installed from ☰ → System → Graphics driver, or from the setup screen's *Change the driver* link if the game won't start at all.

| Problem | What to try |
| --- | --- |
| The game closes, draws white, or misses objects | Tested on one Mali-G720 phone only. Try **PanVK** (☰ → System → Graphics driver): faux123's for newer Malis, FristOneRR's for older ones. |

### Xclipse (Samsung Exynos)

Use the phone's own driver: Turnip and PanVK don't run on Xclipse.

| Problem | What to try |
| --- | --- |
| Anything | Untested on Xclipse. Use the phone's own driver and Graphics **Low**. |

### PowerVR (some Dimensity, Google Tensor G5)

| Problem | What to try |
| --- | --- |
| Anything | Untested on PowerVR. Use the **phone's own driver**, not Turnip or PanVK. |

## By symptom (any phone)

| Problem | What to try |
| --- | --- |
| The game closes at start | Restart once. Then turn mods off. Then try Graphics **Low** and Textures **Half**. Then see your GPU's section for a driver to try. |
| White or black screen | See your GPU's section: on Mali this is the phone's own driver, and PanVK fixes it. On Adreno, try Turnip. |
| Slow or stuttering | Graphics **Low**, Frame rate **30**, a lower 3D render scale. Close other apps. A hot phone slows down, so let it cool. |
| The phone gets hot | Frame rate **30**, Mode **Performance**, and Power → **Battery saver** where the game has it. Take the case off while playing. |
| Short hitches the first time you see something | Normal: the phone prepares new graphics once. They become rarer as you play. |
| Sound crackles | Close other apps. Turn off Android's battery saver. |
| Touch sticks feel off | ☰ → Controls → Touch controls → Sticks → **Floating** puts the stick wherever your thumb lands. |
| A controller isn't recognised | Connect it before starting the game. Hold **−** and **+** together for 1 second to open ☰ from the controller. |
| Lost progress | ☰ → Saves, or the setup screen's **Save data**: export your save as a `.zip` regularly. **Start over** always keeps the old save as a backup. |

## Game-specific problems

| Problem | What to try |
| --- | --- |
| Setup runs for over an hour | Known: the shader step is very slow on a phone. Keep the phone plugged in with the setup screen open. |
| Problems while playing | Gameplay is still lightly tested. Expect problems; a debug report helps anyone helping you. |

## Mods and cheats

- Mods must be made for **Pokémon Legends: Z-A 2.0.2**. A mod for another version can stop the game at its first screen or crash it.
- If the game crashes with mods on, they are turned off at the next start. Turn them back on one at a time to find the one that causes it.
- ☰ → Mods → **Order and notes** warns when two mods replace the same files. The one higher in the list wins.
- Cheats are added in ☰ → Cheats. A cheat for another game version can crash the game: remove it if problems start after adding one.

## If nothing helps

☰ → System → **Make a debug report** saves your logs and your phone's GPU and driver details in one ZIP in `Download/` (`PokemonLegendsZA-debug-report.zip`), and the app shows where it saved it. It contains no game files or saves. Give it to someone helping you, for example in a community thread about Lumiose Native.

The logs are also in `Documents/Lumiose Native/Logs/`. After a crash, the `…-log-previous.txt` file is the run that crashed.

Never share your game files, keys or firmware.
