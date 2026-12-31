/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include "SkfSettingsDialog.h"

#include "Lang.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>
#include <cstdlib>

namespace Ladybird {

static QSettings skf_settings()
{
    return QSettings(QSettings::IniFormat, QSettings::UserScope, "Ladybird", "Ladybird");
}

// Pairs of setting key and the environment variable that RequestServer reads for it.
static constexpr struct {
    char const* key;
    char const* variable;
} skf_keys[] = {
    { "skf/library", "LADYBIRD_SKF_LIBRARY" },
    { "skf/store", "LADYBIRD_SKF_STORE" },
    { "skf/app", "LADYBIRD_SKF_APP" },
    { "skf/container", "LADYBIRD_SKF_CONTAINER" },
    { "skf/pin", "LADYBIRD_SKF_PIN" },
    { "skf/bridge", "LADYBIRD_SKF_BRIDGE" },
    { "skf/ca_file", "LADYBIRD_SKF_CA_FILE" },
};

void SkfSettingsDialog::apply_saved_settings_to_environment()
{
    QSettings settings = skf_settings();
    for (auto const& entry : skf_keys) {
        auto value = settings.value(entry.key).toString();
        if (value.isEmpty())
            continue;
        // An explicitly set environment variable wins over the saved preference.
        if (char const* existing = std::getenv(entry.variable); existing && *existing)
            continue;
        setenv(entry.variable, value.toLocal8Bit().constData(), 0);
    }
}

SkfSettingsDialog::SkfSettingsDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(LadybirdLang::tr("SKF/Ukey 设置", "SKF/Ukey Settings"));
    setModal(true);
    resize(560, 160);

    auto* layout = new QVBoxLayout(this);
    auto* form = new QFormLayout();
    layout->addLayout(form);

    auto add_row = [&](QString const& label, QLineEdit*& field, QString const& filter) {
        field = new QLineEdit(this);
        auto* row = new QHBoxLayout();
        row->addWidget(field);
        auto* browse = new QPushButton(LadybirdLang::tr("浏览…", "Browse…"), this);
        row->addWidget(browse);
        auto* container = new QWidget(this);
        container->setLayout(row);
        form->addRow(label, container);
        if (filter.isEmpty())
            QObject::connect(browse, &QPushButton::clicked, this, [this, field]() {
                auto path = QFileDialog::getExistingDirectory(this, QString(), field->text());
                if (!path.isEmpty())
                    field->setText(path);
            });
        else
            QObject::connect(browse, &QPushButton::clicked, this, [this, field, filter]() {
                auto path = QFileDialog::getOpenFileName(this, QString(), field->text(), filter);
                if (!path.isEmpty())
                    field->setText(path);
            });
    };

    add_row(LadybirdLang::tr("SKF 库 (libxxxskf.so)", "SKF library (libxxxskf.so)"), m_library, "*.so");
    add_row(LadybirdLang::tr("软 Ukey 数据目录", "Soft-Ukey data directory"), m_store, {});
    m_app = new QLineEdit(this);
    form->addRow(LadybirdLang::tr("应用名", "Application name"), m_app);
    m_container = new QLineEdit(this);
    form->addRow(LadybirdLang::tr("容器名", "Container name"), m_container);

    m_pin = new QLineEdit(this);
    m_pin->setEchoMode(QLineEdit::Password);
    auto* pin_row = new QHBoxLayout();
    pin_row->addWidget(m_pin);
    m_save_pin = new QCheckBox(LadybirdLang::tr("保存在本机配置", "Save on this machine"), this);
    pin_row->addWidget(m_save_pin);
    auto* pin_container = new QWidget(this);
    pin_container->setLayout(pin_row);
    form->addRow(LadybirdLang::tr("PIN 码", "PIN"), pin_container);

    add_row(LadybirdLang::tr("签发 CA 证书 (PEM，可选)", "Issuing CA certificate (PEM, optional)"), m_ca_file, "*.pem *.crt");

    auto* note = new QLabel(LadybirdLang::tr("保存后需要重启浏览器才能对新建连接生效。", "Restart the browser for new connections to pick this up."), this);
    layout->addWidget(note);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, this, &SkfSettingsDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    QSettings settings = skf_settings();
    m_library->setText(settings.value("skf/library").toString());
    m_store->setText(settings.value("skf/store").toString());
    m_app->setText(settings.value("skf/app").toString());
    m_container->setText(settings.value("skf/container").toString());
    m_pin->setText(settings.value("skf/pin").toString());
    m_save_pin->setChecked(!settings.value("skf/pin").toString().isEmpty());
    m_ca_file->setText(settings.value("skf/ca_file").toString());
}

void SkfSettingsDialog::accept()
{
    if (m_library->text().isEmpty()) {
        QMessageBox::warning(this, QString(), LadybirdLang::tr("请先选择 SKF 库文件。", "Choose an SKF library first."));
        return;
    }
    if (!m_save_pin->isChecked())
        m_pin->clear();

    QSettings settings = skf_settings();
    settings.setValue("skf/library", m_library->text());
    settings.setValue("skf/store", m_store->text());
    settings.setValue("skf/app", m_app->text());
    settings.setValue("skf/container", m_container->text());
    settings.setValue("skf/ca_file", m_ca_file->text());
    if (m_save_pin->isChecked())
        settings.setValue("skf/pin", m_pin->text());
    else
        settings.remove("skf/pin");

    apply_saved_settings_to_environment();

    // A PIN that is not saved still applies to the connections of this session.
    if (!m_save_pin->isChecked() && !m_pin->text().isEmpty())
        setenv("LADYBIRD_SKF_PIN", m_pin->text().toLocal8Bit().constData(), 1);

    QDialog::accept();
}

}
