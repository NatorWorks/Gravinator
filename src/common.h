// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Sascha Pape
#pragma once
#include <QString>
#include <QMap>
#include <atomic>
#include <cmath>
inline std::atomic<bool> g_english{false};
void applyLanguage(const QString &lang); // "de", "en" or empty for the language of the system
inline QString L(const char *de, const char *en) { return QString::fromUtf8(g_english ? en : de); }
// GRBL settings ($n) as last read from the controller
using GrblSettings = QMap<int, double>;
inline double gs(const GrblSettings &s, int n, double def) {
    auto i = s.find(n);
    return i == s.end() ? def : *i;
}
// a plain font that exists on every system
#ifdef _WIN32
#define UI_SANS "Arial"
#else
#define UI_SANS "sans-serif"
#endif
