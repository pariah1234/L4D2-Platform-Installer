# L4D2 Platform Installer (C++)

Native Windows app (C++17 / Win32, no dependencies) that builds one Versus-ready mod pack:
`Left 4 Dead 2/platform/pak01_dir.vpk`.

## Use
1. Run `L4D2 Platform Installer v10.exe`. It auto-detects Left 4 Dead 2; otherwise click **Find L4D2 Platform Folder**
   and pick the `platform` folder inside the game folder.
2. Add mods to the list:
   - **Add Link / ID** - Steam Workshop items *or collections* (collections are expanded to their items).
   - **Add Files...** or drag & drop - `.vpk`, `.zip`, `.7z`, `.rar` downloaded from GameBanana, GameMaps, ModDB, etc.
     Archives may contain a `.vpk` or loose game files (models, materials, maps, ...).
   - The **Workshop / GameBanana / GameMaps / ModDB** buttons open those sites in your browser.
3. Enter your Steam username (only needed for Workshop items; the account must own L4D2).
4. **Download, Pack & Install**. Merge or Replace if a pack already exists. For Workshop items a SteamCMD
   window opens: type your password / Steam Guard code there.
5. **Revert to Vanilla / Restore** renames the pack to `pak01_dir.vpk.backup` and back.

Mods are merged in list order; later mods win on file clashes.

## How it works
Workshop items download with SteamCMD (appid 550), every mod is unpacked with the game's `bin\vpk.exe`,
merged into `platform\pak01_dir`, and `vpk.exe` packs that folder into `platform\pak01_dir.vpk`.
The previous pack is only replaced after the new one was built successfully.

## Notes
- Your Steam password is never stored or passed on a command line.
- Archives are extracted with the `tar.exe` that ships with Windows 10/11. If a `.rar`/`.7z` fails, extract it
  with 7-Zip and add the `.vpk`.
- Settings: `%LOCALAPPDATA%\L4D2VersusDownloader\l4d2_config.json`.

## Build
    cmake -B build && cmake --build build --config Release     # Visual Studio or MinGW on Windows
    ctest --test-dir build                                      # logic tests (fake vpk/steamcmd; POSIX shell + zip)
Cross-compile from Linux: `cmake -B build-win -DCMAKE_TOOLCHAIN_FILE=mingw-toolchain.cmake`.
