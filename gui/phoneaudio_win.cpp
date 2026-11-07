// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
// Windows: receiving phone sound over Bluetooth is not available yet. Windows 10 (2004+) / 11 can be a
// Bluetooth speaker through the AudioPlaybackConnection API – planned, needs testing on real hardware.
#include "phoneaudio.hpp"

PhoneAudio::PhoneAudio(QObject* parent) : QObject(parent) {}
PhoneAudio::~PhoneAudio() = default;

void PhoneAudio::setEnabled(bool on) {
    if (on && !enabled_)
        emit message(QStringLiteral("Handy-Ton per Bluetooth gibt es unter Windows noch nicht – folgt in einer späteren Version"), false);
    enabled_ = false;
}

void PhoneAudio::startPairing() {
    emit message(QStringLiteral("Handy koppeln: unter Windows bitte über Einstellungen › Bluetooth – Handy-Ton folgt später"), false);
}

QStringList PhoneAudio::pairedPhones() { return {}; }
void PhoneAudio::poll() {}
bool PhoneAudio::ensureSink() { return false; }
void PhoneAudio::releaseStreams() {}
void PhoneAudio::registerAgent(bool) {}
