// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "vizconfig.hpp"
#include "viz/effects.hpp"
#include "viz/engine.hpp"

#include <QSettings>

QList<VizEffectEntry> vizEffects() {
    QList<VizEffectEntry> out;
    for (const auto& e : lgcast::viz::effects())
        out.append({QString::fromStdString(e.id), QString::fromStdString(e.name), QString::fromStdString(e.description)});
    return out;
}

QList<QPair<QString, QString>> vizPalettes() {
    return {{"random", "✦ Zufällig (Wechsel alle 10–30 s)"},
            {"cover", "♫ Cover-Farben (aus dem Albumcover)"},
            {"theme", "Theme-Farben"},
            {"neon", "Neon"},
            {"rainbow", "Regenbogen"},
            {"fire", "Feuer"},
            {"ice", "Eis"},
            {"sunset", "Sonnenuntergang"},
            {"matrix", "Matrix"},
            {"ocean", "Ozean"},
            {"aurora", "Polarlicht"},
            {"lava", "Lava"},
            {"gold", "Gold"},
            {"cyberpunk", "Cyberpunk"},
            {"vaporwave", "Vaporwave"},
            {"candy", "Zuckerwatte"},
            {"forest", "Wald"},
            {"mono", "Silber (monochrom)"},
            {"emerald", "Smaragd"},
            {"ruby", "Rubin"},
            {"sakura", "Kirschblüte"},
            {"autumn", "Herbst"},
            {"tropical", "Tropen"},
            {"deepsea", "Tiefsee"},
            {"toxic", "Giftgrün"},
            {"miami", "Miami"},
            {"copper", "Kupfer & Rosé"},
            {"cosmic", "Kosmos"},
            {"police", "Blaulicht"},
            {"desert", "Wüste"},
            {"electric", "Elektro"},
            {"halloween", "Halloween"},
            {"christmas", "Weihnachten"}};
}

QList<DropStyleEntry> vizDropStyles() {
    QList<DropStyleEntry> out;
    for (const auto& d : lgcast::viz::drop_styles())
        out.append({QString::fromStdString(d.id), QString::fromStdString(d.name), QString::fromStdString(d.description), d.default_on});
    return out;
}

VizConfig VizConfig::load() {
    QSettings s;
    VizConfig c;
    s.beginGroup("viz");
    c.enabled = s.value("enabled", c.enabled).toBool();
    c.mode = s.value("mode", c.mode).toString();
    c.preset = s.value("preset", c.preset).toString();
    QStringList all;
    for (const auto& e : vizEffects()) all << e.id;
    c.pool = s.value("pool", all).toStringList();
    // effects added in a newer version start enabled
    const QStringList known = s.value("known", QStringList{"tunnel", "fireworks", "neonring", "plasma", "hyperspace", "dreamwave"}).toStringList();
    for (const QString& id : all)
        if (!known.contains(id) && !c.pool.contains(id)) c.pool << id;
    c.cycleSeconds = s.value("cycleSeconds", c.cycleSeconds).toInt();
    c.resolution = s.value("resolution", c.resolution).toSize();
    c.fps = s.value("fps", c.fps).toInt();
    c.palette = s.value("palette", c.palette).toString();
    c.sensitivity = s.value("sensitivity", c.sensitivity).toDouble();
    c.quality = s.value("quality", c.quality).toString();
    c.title = s.value("title", c.title).toBool();
    c.cover = s.value("cover", c.cover).toBool();
    c.karaoke = s.value("karaoke", c.karaoke).toBool();
    c.lyricsOnline = s.value("lyricsOnline", c.lyricsOnline).toBool();
    c.stereo = s.value("stereo", c.stereo).toBool();
    c.stereoFormat = s.value("stereoFormat", c.stereoFormat).toString();
    c.depth = s.value("depth", c.depth).toDouble();
    c.drops = s.value("drops", c.drops).toBool();
    QStringList defDrops;
    for (const auto& d : vizDropStyles())
        if (d.defaultOn) defDrops << d.id;
    c.dropStyles = s.value("dropStyles", defDrops).toStringList();
    c.lookRadio = s.value("lookRadio", c.lookRadio).toInt();
    c.lookPc = s.value("lookPc", c.lookPc).toInt();
    c.lookPhone = s.value("lookPhone", c.lookPhone).toInt();
    s.endGroup();
    return c;
}

void VizConfig::save() const {
    QSettings s;
    s.beginGroup("viz");
    s.setValue("enabled", enabled);
    s.setValue("mode", mode);
    s.setValue("preset", preset);
    s.setValue("pool", pool);
    QStringList all;
    for (const auto& e : vizEffects()) all << e.id;
    s.setValue("known", all);
    s.setValue("cycleSeconds", cycleSeconds);
    s.setValue("resolution", resolution);
    s.setValue("fps", fps);
    s.setValue("palette", palette);
    s.setValue("sensitivity", sensitivity);
    s.setValue("quality", quality);
    s.setValue("title", title);
    s.setValue("cover", cover);
    s.setValue("karaoke", karaoke);
    s.setValue("lyricsOnline", lyricsOnline);
    s.setValue("stereo", stereo);
    s.setValue("stereoFormat", stereoFormat);
    s.setValue("depth", depth);
    s.setValue("drops", drops);
    s.setValue("dropStyles", dropStyles);
    s.setValue("lookRadio", lookRadio);
    s.setValue("lookPc", lookPc);
    s.setValue("lookPhone", lookPhone);
    s.endGroup();
}

QStringList VizConfig::toArgs(const QColor& a1, const QColor& a2) const {
    if (!enabled) return {};
    QStringList a = {"--width",   QString::number(resolution.width()),
                     "--height",  QString::number(resolution.height()),
                     "--fps",     QString::number(fps),
                     "--mode",    mode,
                     "--preset",  preset,
                     "--pool",    pool.join(','),
                     "--cycle",   QString::number(cycleSeconds),
                     "--palette", palette,
                     "--accent",  a1.name().mid(1),
                     "--accent2", a2.name().mid(1),
                     "--sensitivity", QString::number(sensitivity, 'f', 2),
                     "--quality", quality};
    if (title) a << "--title";
    if (cover) a << "--cover";
    if (karaoke) a << "--karaoke";
    if (karaoke && lyricsOnline) a << "--lyrics-online";
    if (stereo) a << "--stereo" << stereoFormat << "--depth" << QString::number(depth, 'f', 2);
    if (drops && !dropStyles.isEmpty()) a << "--drops" << dropStyles.join(',');
    // (lgcast-viz uses at least 0.6 s – without any look-ahead nothing could land on the beat)
    a << "--lookahead-radio" << QString::number(lookRadio) << "--lookahead-pc" << QString::number(lookPc)
      << "--lookahead-phone" << QString::number(lookPhone);
    return a;
}
