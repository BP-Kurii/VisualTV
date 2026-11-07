// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "qrcode.hpp"

#include <QLibrary>
#include <QPainter>

namespace {
// the stable public API of libqrencode (qrencode.h)
struct QRcode {
    int version;
    int width;
    unsigned char* data;  // width*width bytes, bit 0 = dark module
};
using EncodeString = QRcode* (*)(const char* string, int version, int level, int hint, int casesensitive);
using FreeCode = void (*)(QRcode*);
constexpr int kLevelM = 1;   // QR_ECLEVEL_M
constexpr int kMode8 = 2;    // QR_MODE_8
}  // namespace

QImage makeQrCode(const QString& text, int module) {
    static QLibrary lib(QStringLiteral("qrencode"), 4);
    static auto encode = reinterpret_cast<EncodeString>(lib.resolve("QRcode_encodeString"));
    static auto release = reinterpret_cast<FreeCode>(lib.resolve("QRcode_free"));
    if (!encode || !release) return {};
    const QByteArray utf8 = text.toUtf8();
    QRcode* qr = encode(utf8.constData(), 0, kLevelM, kMode8, 1);
    if (!qr) return {};
    const int quiet = 4, n = qr->width, size = (n + 2 * quiet) * module;
    QImage img(size, size, QImage::Format_RGB32);
    img.fill(Qt::white);
    QPainter p(&img);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
            if (qr->data[y * n + x] & 1) p.fillRect((x + quiet) * module, (y + quiet) * module, module, module, Qt::black);
    p.end();
    release(qr);
    return img;
}
