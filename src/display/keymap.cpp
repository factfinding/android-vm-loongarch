// SPDX-License-Identifier: GPL-3.0-or-later
#include "keymap.h"

namespace avm {

namespace {
struct Pair {
    quint8 linuxKey, qnum;
};
// The key numbers of the PC: from 1 to 88 both are the same, these are the others. Those with an E0 before them have
// the high bit in QEMU.
constexpr Pair kOthers[] = {
    {89, 0x73},  {92, 0x79},  {93, 0x70},  {94, 0x7b},   // Japanese keys
    {96, 0x9c},  {97, 0x9d},  {98, 0xb5},  {99, 0x54},   // keypad enter, right control, keypad /, print screen
    {100, 0xb8}, {102, 0xc7}, {103, 0xc8}, {104, 0xc9},  // right alt, home, up, page up
    {105, 0xcb}, {106, 0xcd}, {107, 0xcf}, {108, 0xd0},  // left, right, end, down
    {109, 0xd1}, {110, 0xd2}, {111, 0xd3},               // page down, insert, delete
    {113, 0xa0}, {114, 0xae}, {115, 0xb0}, {116, 0xde},  // mute, volume down, volume up, power
    {117, 0x59}, {119, 0xc6}, {121, 0x7e}, {124, 0x7d},  // keypad =, pause, keypad comma, yen
    {125, 0xdb}, {126, 0xdc}, {127, 0xdd},               // left and right logo, menu
    {139, 0x9e}, {158, 0xea}, {159, 0xe9}, {163, 0x99},  // menu, back, forward, next
    {164, 0xa2}, {165, 0x90}, {166, 0xa4}, {172, 0xb2},  // play, previous, stop, home page
    {217, 0xe5},                                         // search
};
}  // namespace

int qnumFromLinux(int k) {
    if ((k >= 1 && k <= 83) || (k >= 86 && k <= 88)) return k;
    for (const Pair& p : kOthers) {
        if (p.linuxKey == k) return p.qnum;
    }
    return 0;
}

}  // namespace avm
