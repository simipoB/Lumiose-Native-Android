# Compatible devices

Which phones and tablets run Lumiose Native (Pokémon Legends: Z-A). Very few have: gameplay is still lightly tested. This page lists what is known.

What matters most is the **graphics chip (GPU)**, more than the phone's brand. To find yours, look up your phone's processor: Snapdragon chips have an **Adreno** GPU, Samsung Exynos chips an **Xclipse** (or Mali on older ones), MediaTek Dimensity and Helio chips a **Mali** (some cheaper ones a PowerVR), Google Tensor G1–G4 a **Mali**, Tensor G5 a **PowerVR**.

**What every device needs:** Android 12 or newer, a 64-bit phone, Vulkan 1.0 or later, about 7 GB of free space, and your own game dump and keys. 8 GB of RAM or more; 12 GB is recommended. On Mali, Xclipse and PowerVR, setup also keeps the game's textures converted for your GPU, which takes more space.

## Tested

| Device | GPU | Notes |
|---|---|---|
| Samsung Galaxy S25+ (Snapdragon 8 Elite) | Adreno 830 | Our test phone |
| A phone with a Mali-G720 | Mali-G720 | Used to test v0.6's fixes for Arm's own Mali driver (a black screen after the title, a dark world) |

## By graphics chip

| GPU | Status |
|---|---|
| **Adreno** | Tested on Adreno 830 only. On other Snapdragon phones, try the **Turnip** driver if the game closes at start. |
| **Mali** | Tested on one Mali-G720 phone. If the game closes, draws white or misses objects, try the **PanVK** driver (☰ → System → Graphics driver, downloaded separately). |
| **Xclipse** | Untested. |
| **PowerVR** | Untested. |

For fixes by phone type, see the [troubleshooting guide](TROUBLESHOOTING.md).

## Your device isn't listed?

The issue page is closed. If it doesn't play and you ask for help, for example in a community thread about Lumiose Native, give your phone's name, its chip and GPU and the app version, and make a debug report (☰ → System → **Make a debug report**: a ZIP in `Download/`). The logs are also in `Documents/Lumiose Native/Logs/`: after a crash, `PokemonLegendsZA-log-previous.txt` is the run that crashed.
