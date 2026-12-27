/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/kmalloc.h>
#include <LibRequests/CertificateInfo.h>
#include <UI/Qt/CardDialog.h>

class QComboBox;
class QLabel;
class QPushButton;

namespace Ladybird {

// The certificate chain of a site, one certificate at a time, with a way to save each one as a PEM file.
class CertificateDialog final : public CardDialog {
public:
    AK_ALLOC_WITH_KMALLOC;

    CertificateDialog(QWidget* parent, Requests::CertificateInfo);

private:
    void show_certificate(size_t index);
    void save_certificate(size_t index);

    Requests::CertificateInfo m_certificate;
    QComboBox* m_certificate_picker { nullptr };
    QLabel* m_details { nullptr };
    QPushButton* m_save_button { nullptr };
};

}
