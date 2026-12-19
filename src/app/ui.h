// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

class QQmlApplicationEngine;

namespace avm {

// Before the QGuiApplication is made
void prepareUi();
// Loads the windows. The Backend must be there. False: they could not be made.
bool loadUi(QQmlApplicationEngine* engine);

}  // namespace avm
