/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <QString>

// Minimal UI-language support for the strings this browser adds on top of upstream. There is no
// Qt translation infrastructure in the project, so the handful of bilingual strings pick between
// their two texts at the call site.
namespace LadybirdLang {

// The UI language: "zh"/"en" (empty = follow the system locale).
// Precedence: the LADYBIRD_UI_LANG environment variable, then the saved preference.
QString language();

void set_language(QString const& language);

// Exports the saved language preference to LADYBIRD_UI_LANG so that child processes (WebContent,
// RequestServer) inherit it; call once at startup.
void publish_language_environment();

// Whether the UI language is Chinese.
bool is_chinese();

// Returns `zh` when the UI language is Chinese, `en` otherwise. Both are UTF-8.
QString tr(char const* zh, char const* en);

}
