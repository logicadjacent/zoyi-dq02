# Agents

This is the **release repository** of the ZT-DQ02 open firmware. Development happens in a separate,
private development repository. Both are active and must be kept in sync.

- **This repo:** releases (tags `v*`, built and published by GitHub Actions) and small bug fixes.
- **The development repo:** heavy development cycles, the reverse-engineering record, host tests and
  the simulator, and the videos. The images in `docs/img/` are generated there.

## Rules
- Commit as **`LogicAdjacent`**, with its GitHub noreply address. No personal names, emails,
  account names or local paths anywhere: files, commit messages, images, metadata.
- `fw/src/`, `fw/CMakeLists.txt`, `fw/cmake/`, `fw/ld/`, `remote/`, `sdk/` and `tools/` match the
  development repo. A fix made here goes back there, and the other way round.
- A fact that changes (a key, a limit, a setting, a command, a test result) is updated in every doc
  that states it: `README.md`, `INSTALL.md`, `docs/`, the help texts in `fw/src/ui_help.c` and
  `fw/src/ui_menu.c`.
- Never add the stock firmware binary, reverse-engineering material, or anything that writes flash
  outside 0x080FD000–0x080FEFFF.
- Licence: GPL-3.0 with the section 7 permission in `NOTICE`.

## A release
1. Bump `FW_VERSION` in `fw/CMakeLists.txt` (here and in the development repo).
2. Add a `## vX.Y.Z` section to `CHANGELOG.md`: it becomes the release notes.
3. Commit, tag `vX.Y.Z`, push the tag. CI fails if the tag and `FW_VERSION` differ.

Building and CI: [docs/building.md](docs/building.md).
