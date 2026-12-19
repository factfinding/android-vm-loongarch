// SPDX-License-Identifier: GPL-3.0-or-later
// The names of the program. Only this file changes when it gets its final name.
#pragma once

namespace avm {

// Directory name under ~/.local/share and $XDG_RUNTIME_DIR, and the desktop file's name
inline constexpr char kAppId[] = "android-vm";
// What the user sees
inline constexpr char kAppName[] = "安卓虚拟机";

// Where the program finds the newest Android image. Empty until there is such a place: then only files on this
// computer can be installed.
inline constexpr char kManifestUrl[] = "";

}  // namespace avm
