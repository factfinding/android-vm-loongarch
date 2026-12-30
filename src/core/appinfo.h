// SPDX-License-Identifier: GPL-3.0-or-later
// The names of the program. Only this file changes when it gets its final name.
#pragma once

namespace avm {

// Directory name under ~/.local/share and $XDG_RUNTIME_DIR, and the desktop file's name
inline constexpr char kAppId[] = "android-vm";
// What the user sees
inline constexpr char kAppName[] = "安卓虚拟机";

// Where the program finds the newest Android image (scripts/manifest.py). When it is empty, only files on this computer
// can be installed.
inline constexpr char kManifestUrl[] =
    "https://github.com/factfinding/waydroid-loongarch64-builds/releases/download/android-vm/manifest.json";
// Where the user downloads the program by hand
inline constexpr char kReleasesUrl[] = "https://github.com/factfinding/android-vm-loongarch/releases";

}  // namespace avm
