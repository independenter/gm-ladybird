/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <QDialog>

class QLineEdit;
class QCheckBox;

namespace Ladybird {

// Lets the user import a Ukey SKF (GM/T 0016) library into the browser: pick the library, its soft
// store, the container, and the PIN that client-certificate signing needs. The values are saved as
// QSettings and exported as the LADYBIRD_SKF_* environment variables that RequestServer reads when
// it starts, so a change takes effect for connections made after a browser restart.
class SkfSettingsDialog final : public QDialog {
    Q_OBJECT

public:
    explicit SkfSettingsDialog(QWidget* parent = nullptr);

    // Exports the saved SKF settings to the process environment. Environment variables that are
    // already set win, so a launch script can still override the saved values.
    static void apply_saved_settings_to_environment();

private:
    QWidget* make_row(QString const& label, QLineEdit*& field, bool is_directory, QString const& filter = {});
    void accept() override;

    QLineEdit* m_library { nullptr };
    QLineEdit* m_store { nullptr };
    QLineEdit* m_app { nullptr };
    QLineEdit* m_container { nullptr };
    QLineEdit* m_pin { nullptr };
    QCheckBox* m_save_pin { nullptr };
    QLineEdit* m_ca_file { nullptr };
};

}
