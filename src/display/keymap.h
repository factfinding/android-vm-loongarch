// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QtGlobal>

namespace avm {

// Linux's number of a key (KEY_A is 30) -> QEMU's; 0 when QEMU has none
int qnumFromLinux(int linuxKey);

// Qt's number of a key, which has the same meaning with Wayland and X11 -> Linux's
constexpr int linuxFromNative(quint32 nativeScanCode) { return int(nativeScanCode) - 8; }

namespace keys {
inline constexpr int kVolumeDown = 114, kVolumeUp = 115, kBack = 158, kHome = 172;
inline constexpr int kLeftAlt = 56, kTab = 15;
}  // namespace keys

}  // namespace avm
