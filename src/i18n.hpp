// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 Patrick Baumgartner
#pragma once
// Translations: language/<code>.json files with fixed ids ({"main.play": "Wiedergabe", …}). Every program calls
// i18n::init() at start; texts are looked up with tr("id"). English is the base language: fallback chain
// chosen language → English → the id itself. Without a configured language the system language is used if a
// file exists for it, else English. Optional flag: language/<code>.png (the GUI shows a globe without one). Placeholders (%1, %2 …) and HTML stay as they are in the translations.
//
// Language files are searched in (later ones add/override entries):
//   <program folder>/language            (Windows, development build)
//   <program folder>/../share/visualtv/language   (Linux installation)
//   <user data>/visualtv/language          (own / additional languages, no admin rights needed)
// Plugins may ship "<plugin file name>.<code>.json" next to their library (see plugins.cpp).
// The chosen language ("" = system language) is kept in <config>/language.conf (written by the GUI).
#include <initializer_list>
#include <string>
#include <vector>

namespace visualtv::i18n {

struct Language {
    std::string code;    // "de", "en", "ja" …
    std::string name;    // native name from the file's "_meta.name", e.g. "Deutsch", "日本語"
};

// Load the language: `code` if given, else the configured one, else the system language (else English).
void init(const std::string& code = "");
// Translation of `id` (UTF-8). Never null; unknown ids come back as the id itself.
const char* tr(const char* id);
// For texts that have their own default (plugin and effect names): the translation, or `fallback`.
std::string tr_or(const std::string& id, const std::string& fallback);
bool has(const std::string& id);
// tr(id) with %1, %2 … replaced by `args` (for code without Qt's QString::arg)
std::string fmt(const char* id, std::initializer_list<std::string> args);  // a translation exists (in the chosen language or English)

std::string current();                    // code of the loaded language
std::vector<Language> available();        // every language file found, sorted by code
std::string configured();                 // "" = follow the system
void set_configured(const std::string& code);  // takes effect at the next start
std::string system_language();            // two-letter code of the system's UI language
std::vector<std::string> dirs();          // language folders that exist

// Merge a language file of a plugin (`base` = path without ".<code>.json"): its English and chosen-language
// entries join the tables.
void add_plugin_files(const std::string& base);

}  // namespace visualtv::i18n
