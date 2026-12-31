# Yggdrasil HD Converter

Makes an HD texture pack for Dragon Quest XI on the 3DS out of your own copy of Dragon Quest XI S on Steam.

The 3DS game and the PC game share a lot of their item drawings. The Converter finds the drawings that match one to one and fits the PC version to each 3DS texture, at four times the size.

## Features

- 860 textures: 840 item pictures, plus 20 for the casino and menus
- Uses the game's own drawings, no AI upscaling
- Finds the Steam game on its own
- Runs on Windows and Linux, and on Android through the web page

## How it works

The program reads both of your games and writes PNG files that Azahar loads. Your games aren't changed. There is no artwork inside the program, so it does nothing without both games.

## Requirements

- Dragon Quest XI S from Steam, installed. Copies from other stores aren't tested.
- The Japanese 3DS game as a decrypted `.3ds` file. CIA files don't work.
- [Azahar](https://azahar-emu.org) or another emulator that loads custom textures. It doesn't work on a real 3DS.

It goes well with the [World Tree English translation](https://github.com/World-Tree-Translation/DragonQuestXI3DSTranslation). Give the Converter the game file from before you patched it.

## In your browser

Download `yggdrasil.html` from the [releases page](https://github.com/simplysanatori/yggdrasil-hd-converter/releases) and open it in Chrome, on a PC or Android. Select your 3DS game and the PC game's folder, then press **Start**. It makes the HD textures and the voices, and nothing leaves your device.

## Install

1. Download the zip for your system from the [releases page](https://github.com/simplysanatori/yggdrasil-hd-converter/releases) and unpack it.
2. Put your `.3ds` file in the same folder.
3. Open a terminal in that folder. On Windows, right-click inside the folder and pick **Open in Terminal**.
4. Run this with your own file name:

Windows:

```
.\yggdrasil-hd-converter.exe --3ds "Dragon Quest XI.3ds" --out 0004000000199200
```

Linux:

```
./yggdrasil-hd-converter --3ds "Dragon Quest XI.3ds" --out 0004000000199200
```

If it can't find the Steam game, add `--pc` and the game's folder in quotes.

## First run

1. In Azahar, right-click Dragon Quest XI and pick **Open** > **Custom Texture Location**.
2. Copy everything inside the new `0004000000199200` folder into it.
3. Turn on **Use custom textures** in the graphics settings.

## Yggdrasil Dub

The 3DS films have subtitles but no voices. This second program in the download takes the voices from your PC game and puts them in the 3DS films at the right moments. The picture stays the same.

1. Open a terminal in the folder, the same way as for the textures.
2. Run this with your own file name:

```
.\yggdrasil-dub.exe --3ds "Dragon Quest XI.3ds" --out dub
```

On Linux it's `./yggdrasil-dub` with the same options. For Japanese voices, add `--voices jp`.

3. In Azahar, right-click Dragon Quest XI and pick **Open** > **Mods Location**.
4. Copy the `romfs` folder from `dub` into it. If you have the English translation there, let the folders merge.

Only the films with speech change. Scenes the game draws itself stay silent.

## Troubleshooting

- **"That is a CIA file"**: use the `.3ds` file of the game.
- **"The output folder isn't empty"**: pick a new folder name, or add `--overwrite`.
- **"Skipped" lines at the end**: those textures are left out, and the game shows its own.

## Reporting a problem

[Open an issue](https://github.com/simplysanatori/yggdrasil-hd-converter/issues) with what the program printed. Don't attach game files.

## More

- [Building it yourself](BUILD.md)

## Credits

- [World Tree Translation](https://github.com/World-Tree-Translation) for the English translation
- [miniz](https://github.com/richgel999/miniz), [bcdec](https://github.com/iOrange/bcdec) and [CityHash](https://github.com/google/cityhash)
- [vgmstream](https://github.com/vgmstream/vgmstream), for the clHCA sound decoder

## Licence

MIT. Not affiliated with Square Enix or Nintendo. Dragon Quest is a trademark of Square Enix.
