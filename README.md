# God of War: Ascension on macOS and iPadOS

My fork of [BilalReloaded's PC port](https://github.com/bc160201983/GoW-Ascension-Recomp), a static recompilation of the PS3 game, built for Apple silicon: a macOS program and an iPadOS app. To play on Windows, use the upstream repository and its releases.

> [!IMPORTANT]
> **No game code or game data is in this repository.** You need your own legally dumped copy of the game (the European disc BCES01741 or the US disc BCUS98232, version 1.00) and you translate it yourself with the steps below. What you make from it is made from the game, so do not share it.
>
> This is a fan project. It is not affiliated with Sony Interactive Entertainment or Santa Monica Studio. God of War is a trademark of Sony Interactive Entertainment.

## Status: shelved

| | Result |
|---|---|
| Mac (M5 Pro) | Runs at the game's 30 fps cap. |
| iPad mini (A20 Pro) | Boots, menus at 30 fps, controllers (Razer Kishi tested), saves and movies work. **Gameplay runs at about 12 fps**, with every CPU core busy. |
| iPad Pro (M1) | Never tested. |

The iPad is limited by its CPU, not its GPU. The PS3's six SPUs did the game's geometry, animation and physics, and here all of that runs on the iPad's CPU cores next to the main game code; the iPad mini has two performance cores. The upstream Windows release is faster than this source because it ships hand-written native SPU code that is not published. The lever left is rewriting the heaviest SPU jobs (the per-draw geometry job first) as native NEON or GPU code.

## What this fork adds

- macOS and Linux scripts to make the sources from your EBOOT and build them (`ascension/scripts/apple`).
- The runtime and the game built for macOS on Apple silicon, with POSIX stand-ins for the Win32 calls.
- The Direct3D 12 renderer on Apple through vkd3d (D3D12 to Vulkan) and MoltenVK (Vulkan to Metal).
- An iPadOS app: a scene-based UIKit host, SDL2 for controllers and audio, FFmpeg's MPEG-2 and H.264 decoders linked in for the movies, and scripts for the dependencies, the build and the signing.
- Darwin fixes: SPU halts without a signal-mask syscall, memory queries through `vm_region_64`.

## Building

On a Mac with Xcode, CMake, Ninja and Homebrew. Settings go in `ascension/.env` (never committed); `scripts/apple/env.sh` lists them.

### 1. Your EBOOT

Decrypt your own disc's `PS3_GAME/USRDIR/EBOOT.BIN` to `EBOOT.ELF` (RPCS3: *Utilities > Decrypt PS3 Binaries*) and put it at `work/pristine/EBOOT.ELF`. A US EBOOT is first converted to the European one the port is built from:

```
python3 -c "import sys; sys.path.insert(0, 'ascension/launcher/app'); import us_eboot; open(sys.argv[2], 'wb').write(us_eboot.to_eu(open(sys.argv[1], 'rb').read()))" US-EBOOT.ELF work/pristine/EBOOT.ELF
```

Then make the game's sources:

```
ascension/scripts/apple/prepare.sh
```

### 2. Mac

```
ascension/scripts/apple/build.sh
ascension/build/macos/AscensionRecomp <disc>/PS3_GAME/USRDIR/EBOOT.ELF
```

`build.sh` lists the Homebrew packages it needs. With `VKD3D_DIR` set in `.env` it draws through vkd3d and MoltenVK.

### 3. iPad

```
ascension/scripts/apple/ios-deps.sh
ascension/scripts/apple/build-ios.sh
ascension/scripts/apple/sign-ios.sh --device <devicectl id> --launch
```

- `ios-deps.sh` builds MoltenVK, vkd3d, SDL2 and FFmpeg as static iOS libraries, once.
- Signing needs `IOS_SIGN_IDENTITY` and `IOS_PROFILE` in `.env`: a development profile for an App ID with the Extended Virtual Addressing and Increased Memory Limit capabilities (set them in the developer portal; the App Store Connect API cannot). Use your own bundle ID: change the `ASCENSION_IOS_BUNDLE_ID` default in `ascension/CMakeLists.txt` before the first `build-ios.sh`.
- Copy the disc folder into the app's Documents as `disc` with Finder or the Files app, with the decrypted `EBOOT.ELF` in `disc/PS3_GAME/USRDIR`.
- Saves live in Documents under `gamedata/dev_hdd0/home/00000001/savedata`; RPCS3 save folders copied there load.
- `Documents/gowa.env` takes `KEY=VALUE` lines that override the environment; the log is in the app's `Library/Logs/gowa.log`.

## Credits

- BilalReloaded: the PC port this fork is built on ([GoW-Ascension-Recomp](https://github.com/bc160201983/GoW-Ascension-Recomp)).
- [ps3recomp](https://github.com/sp00nznet/ps3recomp) by sp00nznet and contributors: the recompiler, the runtime and the system libraries (MIT). See `ps3kit/CONTRIBUTORS.md`.
- `ascension/tools/decrypt_self.py` comes from the [Twisted Metal](https://github.com/sp00nznet/twistedmetal) port (MIT).
- `ascension/launcher/app/unself.py` is a port of part of [RPCS3](https://github.com/RPCS3/rpcs3)'s `Crypto/unself.cpp` (GPL-2.0).
- RPCS3 community patches for God of War: Ascension 1.04 by ZEROx and illusion, ported to 1.00.
- [MoltenVK](https://github.com/KhronosGroup/MoltenVK) (Apache-2.0), [vkd3d](https://gitlab.winehq.org/wine/vkd3d) (LGPL-2.1), AMD FidelityFX (MIT), SMAA (MIT), the ATRAC3+ decoder from PPSSPP / FFmpeg (LGPL-2.1), stb_image (public domain), SDL2 (zlib), FFmpeg (LGPL), the Cinzel font (SIL Open Font License).

## Licence

The port's own code (everything in `ascension/` unless a file says otherwise) is MIT, see `LICENSE`. `ps3kit/` is MIT (ps3recomp), see `ps3kit/LICENSE`. Third-party code keeps its own licence; the texts are in `licenses/`. `ascension/launcher/app/unself.py` is GPL-2.0 because it is derived from RPCS3.
