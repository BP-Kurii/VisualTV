// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// Windows: receiving phone sound over Bluetooth is not available yet. Windows 10 (2004+) / 11 can be a
// Bluetooth speaker through the AudioPlaybackConnection API – planned, needs testing on real hardware.
#include "phoneaudio.hpp"
#include "i18n_qt.hpp"

PhoneAudio::PhoneAudio(QObject* parent) : QObject(parent) {}
PhoneAudio::~PhoneAudio() = default;

void PhoneAudio::setEnabled(bool on) {
    if (on && !enabled_)
        emit message(T("phoneaudio.win.unavailable"), false);
    enabled_ = false;
}

void PhoneAudio::startPairing() {
    emit message(T("phoneaudio.win.pair_hint"), false);
}

QStringList PhoneAudio::pairedPhones() { return {}; }
void PhoneAudio::poll() {}
bool PhoneAudio::ensureSink() { return false; }
void PhoneAudio::releaseStreams() {}
void PhoneAudio::registerAgent(bool) {}
