// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#include "vizconfig.hpp"
#include "i18n_qt.hpp"
#include "viz/effects.hpp"
#include "viz/engine.hpp"

#include <QSettings>

QList<VizEffectEntry> vizEffects() {
    QList<VizEffectEntry> out;
    for (const auto& e : visualtv::viz::effects())
        out.append({QString::fromStdString(e.id), QString::fromStdString(e.name), QString::fromStdString(e.description)});
    return out;
}

QList<QPair<QString, QString>> vizPalettes() {
    return {{"random", T("viz.palette.random")},
            {"cover", T("viz.palette.cover")},
            {"theme", T("viz.palette.theme")},
            {"neon", T("viz.palette.neon")},
            {"rainbow", T("viz.palette.rainbow")},
            {"fire", T("viz.palette.fire")},
            {"ice", T("viz.palette.ice")},
            {"sunset", T("viz.palette.sunset")},
            {"matrix", T("viz.palette.matrix")},
            {"ocean", T("viz.palette.ocean")},
            {"aurora", T("viz.palette.aurora")},
            {"lava", T("viz.palette.lava")},
            {"gold", T("viz.palette.gold")},
            {"cyberpunk", T("viz.palette.cyberpunk")},
            {"vaporwave", T("viz.palette.vaporwave")},
            {"candy", T("viz.palette.candy")},
            {"forest", T("viz.palette.forest")},
            {"mono", T("viz.palette.mono")},
            {"emerald", T("viz.palette.emerald")},
            {"ruby", T("viz.palette.ruby")},
            {"sakura", T("viz.palette.sakura")},
            {"autumn", T("viz.palette.autumn")},
            {"tropical", T("viz.palette.tropical")},
            {"deepsea", T("viz.palette.deepsea")},
            {"toxic", T("viz.palette.toxic")},
            {"miami", T("viz.palette.miami")},
            {"copper", T("viz.palette.copper")},
            {"cosmic", T("viz.palette.cosmic")},
            {"police", T("viz.palette.police")},
            {"desert", T("viz.palette.desert")},
            {"electric", T("viz.palette.electric")},
            {"halloween", T("viz.palette.halloween")},
            {"christmas", T("viz.palette.christmas")}};
}

QList<DropStyleEntry> vizDropStyles() {
    QList<DropStyleEntry> out;
    for (const auto& d : visualtv::viz::drop_styles())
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
    c.songInfoOnline = s.value("songInfoOnline", c.songInfoOnline).toBool();
    c.rampSeconds = s.value("rampSeconds", c.rampSeconds).toInt();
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
    s.setValue("songInfoOnline", songInfoOnline);
    s.setValue("rampSeconds", rampSeconds);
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
    if (songInfoOnline) a << "--songinfo-online";
    a << "--ramp" << QString::number(rampSeconds);
    if (stereo) a << "--stereo" << stereoFormat << "--depth" << QString::number(depth, 'f', 2);
    if (drops && !dropStyles.isEmpty()) a << "--drops" << dropStyles.join(',');
    // (visualtv-viz uses at least 0.6 s – without any look-ahead nothing could land on the beat)
    a << "--lookahead-radio" << QString::number(lookRadio) << "--lookahead-pc" << QString::number(lookPc)
      << "--lookahead-phone" << QString::number(lookPhone);
    return a;
}
