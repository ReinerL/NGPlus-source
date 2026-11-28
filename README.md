# NGPlus: source of the compiled parts

NGPlus is a free, non-commercial mod for the Far Cry campaign (Far Cry 1, patch 1.4):
[Nexus Mods](https://www.nexusmods.com/farcry/mods/697), [ModDB](https://www.moddb.com/mods/ngplus).

Most of the mod is Lua scripts, models, textures and sounds, and they ship as they are in the download.
The scripts are plain text, including the launcher `FarCry_NGPlus.cmd` and `Mods/FarCryNGPlus/ngplus_prelaunch.ps1`.
This repository holds the source of the two parts that ship compiled. Version: 0.8.0.

| Shipped file | Source here |
|---|---|
| `Mods/FarCryNGPlus/Bin32/CryGame.dll` | `SDKFILES/Sources/CryGame C++/Solution1/CryGame` and `CryCommon` |
| `FarCryNGPlus-0.8.0-Setup.exe` | `Mods/FarCryNGPlus/tools/release/installer` |

**CryGame.dll** is Far Cry's game DLL. Crytek published its source in the CryENGINE MOD SDK 1.4 so that mods could change it.
NGPlus loads its own CryGame.dll from the mod folder when the game starts with `-MOD:FarCryNGPlus`; the game's own files are not touched.
Every NGPlus change to Crytek's files is marked with an `[NGP]` comment, and the files whose names start with `NGP` are new.

**The installer** is an [Inno Setup 6](https://jrsoftware.org/isinfo.php) script, `NGPlus.iss`.
It installs exactly the files of the zip download. The pictures of its pages are drawn by `make_installer_art.py` from the mod's PDA texture (`Mods/FarCryNGPlus/Textures/NGPlus/ui/PDA.tga`). Its loading tips come from the mod's string table (`Mods/FarCryNGPlus/locales/ngplus.tsv`).

## Building CryGame.dll

You need the toolchain Crytek used for Far Cry 1.4:

- Microsoft Visual C++ Toolkit 2003 (cl and link 13.10);
- the `include` and `lib` folders of Visual Studio .NET 2003 (`Vc7`), for `msvcrt.lib` / `msvcprt.lib`, which the toolkit lacks;
- Microsoft Platform SDK 2003;
- DirectX SDK (June 2010);
- the CryENGINE MOD SDK 1.4 for Far Cry, for two folders of its `Sources\CryGame C++\Solution1`: `STLPORT` (STLport 4.6) and `binksdk` (RAD Game Tools' Bink headers and import library). They are not part of this repository;
- Python 3.

Then run:

```
python build_crygame.py --sdk "<MOD SDK>\Sources\CryGame C++\Solution1"
```

The script copies `STLPORT` and `binksdk` from the SDK next to `CryGame` (once), compiles every `.cpp` of `CryGame` with the release flags and links `build\CryGame.dll`.
Pass `--toolkit`, `--vs2003`, `--psdk` and `--dxsdk` when the tools are not in the default folders (`python build_crygame.py --help`).
A build has the same size and the same code as the released DLL. The bytes still differ where a build records when and where it was made:

- the link time (in the PE header and the export table) and the compile date (one `__DATE__` string);
- the full path of one header that the compiler embeds (`CryCommon\EntityDesc.h`). A path of another length moves the data after it, and with it the addresses that point there;
- the order of a few global variables of `NGPWeaponMaterials.cpp`. They are in an anonymous namespace, whose name the compiler makes from the source file's path, and the linker lays them out by name, so the addresses that point to them differ.

## Building the installer

You need Inno Setup 6, Python 3 with Pillow, Windows 10 or 11 (for the Bahnschrift font) and the zip download of the same version.

```
python build_installer.py FarCryNGPlus-0.8.0.zip
```

The script unpacks the zip, sets the file times of the mod's shader sources and their compiled caches (the game uses a compiled shader only when its time equals its source's, and unpacking resets every time), draws the installer's pictures and compiles `NGPlus.iss`.
This writes `build\installer\FarCryNGPlus-0.8.0-Setup.exe`.

## License

The CryGame source is Crytek's, from the CryENGINE MOD SDK for Far Cry, with NGPlus's changes.
Everything here is distributed under the SDK's license, [EULA_CryENGINE_MOD_SDK.txt](EULA_CryENGINE_MOD_SDK.txt): free of charge, non-commercial and by electronic means only.
NGPlus is made by UnReiner. It is not affiliated with or endorsed by Crytek or Ubisoft.
