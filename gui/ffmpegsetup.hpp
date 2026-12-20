// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// FFmpeg is not part of VisualTV (separate project, own licence) but needed for nearly everything. At start
// the GUI checks for ffmpeg + ffprobe; if they are missing it explains why and offers to set them up – after
// the user has read and accepted FFmpeg's licence:
//   Windows: download the current GPL build (BtbN, GitHub), unpack it to %LOCALAPPDATA%\visualtv\ffmpeg\bin and
//            add that folder to the user's PATH
//   Linux:   install the distribution's package (pkexec apt-get install ffmpeg)
#include <QObject>

class QWidget;

namespace ffmpegsetup {
bool available();                     // ffmpeg and ffprobe can be started
void checkAtStart(QWidget* parent);   // shortly after start: ask to set up if missing
bool runSetup(QWidget* parent);       // licence → download/install → verify; true if ffmpeg works afterwards
}  // namespace ffmpegsetup
