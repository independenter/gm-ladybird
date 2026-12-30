/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include "Lang.h"

#include <QLocale>
#include <QSettings>
#include <cstdlib>

namespace LadybirdLang {

static QString saved_language()
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, "Ladybird", "Ladybird");
    return settings.value("ui_lang").toString();
}

QString language()
{
    if (char const* env = std::getenv("LADYBIRD_UI_LANG"))
        return QString::fromLocal8Bit(env);
    return saved_language();
}

void set_language(QString const& language)
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, "Ladybird", "Ladybird");
    settings.setValue("ui_lang", language);
}

bool is_chinese()
{
    QString const language = LadybirdLang::language().toLower();
    if (language.startsWith("zh"))
        return true;
    if (language.startsWith("en"))
        return false;
    return QLocale::system().language() == QLocale::Chinese;
}

QString tr(char const* zh, char const* en)
{
    return is_chinese() ? QString::fromUtf8(zh) : QString::fromUtf8(en);
}

}
