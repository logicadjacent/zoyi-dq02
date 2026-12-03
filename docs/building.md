# Building

GitHub Actions ([.github/workflows/build.yml](../.github/workflows/build.yml)) builds everything on
every push and pull request:

| Job | What it builds | Artifact |
|---|---|---|
| firmware | `zt-dq02-<version>.bin`, plus the `.elf` and `.map` for debugging | `firmware`, `firmware-debug` |
| pc-linux | `zoyi-dq02-gui` and `zoyi-dq02-cli` for Linux, after `go vet` and the tests | `zoyi-dq02-linux-amd64.tar.gz` |
| pc-windows | the same for Windows, cross-built with mingw-w64 | `zoyi-dq02-windows-amd64.zip` |
| sdk | the C SDK example; the Python wheel and sdist | `zoyi_dq02-<version>-py3-none-any.whl`, `.tar.gz` |

**Releases:** pushing a tag `v1.2.3` builds the same artifacts and publishes a GitHub release with
them. The release notes are the matching `## v1.2.3` section of [CHANGELOG.md](../CHANGELOG.md).
The firmware job fails if the tag does not match `FW_VERSION` in `fw/CMakeLists.txt`.

## Firmware

Needs:
- `arm-none-eabi-gcc` with newlib (CI uses Arch Linux's package);
- CMake 3.20+ and Ninja;
- Python 3 and git.

```sh
tools/fetch_third_party.sh                 # Artery AT32F403A BSP -> third_party/ (pinned commit)
cmake -S fw -B fw/build -G Ninja
cmake --build fw/build                      # -> fw/build/zt_dq02_fw.bin
```

- The build runs `tools/check_image.py` on the image. It checks the vector table (stack pointer in
  SRAM, reset vector inside the app) and that the image stays below the settings pages.
- **Version:** `FW_VERSION` in `fw/CMakeLists.txt`, or `-DFW_VERSION=x.y.z`.
- **Date:** shown on the About screen, from the last commit (`git log -1`), else the build day.
  `-DFW_DATE=` overrides it.
- See [fw/README.md](../fw/README.md) for the source layout.

**Generated sources** in `fw/src/gen/` are committed. Regenerate them after changing a font, an icon
or a picture (needs Python with Pillow):

```sh
python3 tools/gen_font.py remote/internal/assets/DroidSansMono.ttf remote/internal/assets/DejaVuSans-Bold.ttf fw/src/gen/font.c
python3 tools/gen_icons.py fw/src/gen/icons.c fw/src/gen/icons.h remote/internal/assets/icons.png
python3 tools/gen_images.py fw/src/gen/images.c fw/src/gen/images.h remote/internal/assets
```

The icon atlas and the pictures are shared with the PC window, so rebuild it after regenerating
them.

## PC programs

Go 1.26+. On Linux, a C compiler and the X11/OpenGL development packages for GLFW
(`libgl1-mesa-dev xorg-dev` on Debian/Ubuntu).

```sh
make -C remote            # zoyi-dq02-gui, zoyi-dq02-cli
make -C remote test       # go vet + go test -race
make -C remote windows    # dist/*.exe, needs mingw-w64
```

See [remote/README.md](../remote/README.md).

## SDKs

```sh
make -C sdk/c                          # the C example (make windows: mingw-w64)
python -m build sdk/python             # wheel and sdist
ZOYI_PORT=/dev/ttyACM0 python -m pytest sdk/python/tests   # against a meter
```
