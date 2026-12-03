#!/bin/sh
# Fetch the Artery AT32F403A/407 BSP into third_party/ (not committed; linked into the firmware).
# Pinned to the commit the firmware was built and tested with.
set -e
BSP_URL=https://github.com/ArteryTek/AT32F403A_407_Firmware_Library.git
BSP_REV=29f8bfd95b190fa38070d2e0fbbb9f3871b0b3f5
mkdir -p "$(dirname "$0")/../third_party"
cd "$(dirname "$0")/../third_party"
if [ ! -d AT32F403A_407_Firmware_Library ]; then
  git init -q AT32F403A_407_Firmware_Library
  git -C AT32F403A_407_Firmware_Library fetch -q --depth 1 "$BSP_URL" "$BSP_REV"
  git -C AT32F403A_407_Firmware_Library checkout -q FETCH_HEAD
fi
