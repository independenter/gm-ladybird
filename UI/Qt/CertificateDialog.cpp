/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/ByteString.h>
#include <LibCore/File.h>
#include <UI/Qt/CertificateDialog.h>
#include <UI/Qt/Icon.h>
#include <UI/Qt/Lang.h>
#include <UI/Qt/StringUtils.h>

#include <QComboBox>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QStringList>
#include <QVBoxLayout>

namespace Ladybird {

static QString field_row(QString const& name, QString const& value)
{
    if (value.isEmpty())
        return {};
    return QStringLiteral("<tr><td><b>%1</b></td><td>%2</td></tr>").arg(name, value.toHtmlEscaped());
}

CertificateDialog::CertificateDialog(QWidget* parent, Requests::CertificateInfo certificate)
    : CardDialog(parent, "Site certificate", qstring_from_ak_string(certificate.host))
    , m_certificate(std::move(certificate))
{
    m_certificate_picker = new QComboBox(&card());
    for (auto const& element : m_certificate.elements)
        m_certificate_picker->addItem(qstring_from_ak_string(element.subject));
    // The leaf is the certificate that the site presented, so it is the one to show first.
    m_certificate_picker->setCurrentIndex(0);
    connect(m_certificate_picker, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (index >= 0)
            show_certificate(static_cast<size_t>(index));
    });
    content_layout().addWidget(m_certificate_picker);

    m_details = create_card_dialog_label({}, &card());
    m_details->setTextFormat(Qt::RichText);
    m_details->setWordWrap(true);
    m_details->setTextInteractionFlags(Qt::TextSelectableByMouse);
    content_layout().addWidget(m_details);

    auto* button_row = new QHBoxLayout;
    m_save_button = new QPushButton("Save…", &card());
    m_save_button->setObjectName("LadybirdCertificateDialogSave");
    connect(m_save_button, &QPushButton::clicked, this, [this] {
        save_certificate(static_cast<size_t>(m_certificate_picker->currentIndex()));
    });
    button_row->addWidget(m_save_button);
    button_row->addStretch();
    content_layout().addLayout(button_row);

    add_dismiss_button("Close");
    show_certificate(0);
}

static QString certificate_error_reasons(Requests::CertificateError errors)
{
    QStringList reasons;
    if (has_flag(errors, Requests::CertificateError::SelfSigned))
        reasons.append("The certificate is self-signed or issued by an untrusted authority");
    if (has_flag(errors, Requests::CertificateError::UnknownIssuer))
        reasons.append("The issuer of the certificate is not trusted");
    if (has_flag(errors, Requests::CertificateError::Expired))
        reasons.append("The certificate has expired");
    if (has_flag(errors, Requests::CertificateError::NotYetValid))
        reasons.append("The certificate is not yet valid");
    if (has_flag(errors, Requests::CertificateError::NameMismatch))
        reasons.append("The certificate does not match the name of the site");
    if (has_flag(errors, Requests::CertificateError::Other))
        reasons.append("The certificate failed verification");
    return reasons.join("; ");
}

void CertificateDialog::show_certificate(size_t index)
{
    if (index >= m_certificate.elements.size())
        return;
    auto const& element = m_certificate.elements[index];

    QString san_names;
    for (auto const& name : element.subject_alternative_names) {
        if (!san_names.isEmpty())
            san_names.append(", ");
        san_names.append(qstring_from_ak_string(name));
    }

    auto details = QStringLiteral("<table width=\"100%\" cellspacing=\"0\" cellpadding=\"2\">");
    details += field_row("Subject", qstring_from_ak_string(element.subject));
    details += field_row("Issuer", qstring_from_ak_string(element.issuer));
    if (!san_names.isEmpty())
        details += field_row("Subject alternative names", san_names);
    details += field_row("Valid from", qstring_from_ak_string(element.not_before));
    details += field_row("Valid until", qstring_from_ak_string(element.not_after));
    details += field_row("Serial number", qstring_from_ak_string(element.serial_number));
    details += field_row("Signature algorithm", qstring_from_ak_string(element.signature_algorithm));
    // Protocol row: the certificate stack first, plus a PQC note when the key exchange or the
    // chain itself is post-quantum (negotiated_group carries e.g. X25519MLKEM768).
    ByteString pq_group = m_certificate.negotiated_group;
    bool pq = pq_group.contains("mlkem"sv, CaseSensitivity::CaseInsensitive)
        || (!m_certificate.elements.is_empty()
            && m_certificate.elements.first().signature_algorithm.contains("mldsa"sv, CaseSensitivity::CaseInsensitive));
    details += field_row("Protocol", m_certificate.is_ntls
            ? (pq ? LadybirdLang::tr("国密 TLCP · PQC", "GM (TLCP) · PQC")
                  : LadybirdLang::tr("国密 TLCP", "GM (TLCP)"))
            : (pq ? LadybirdLang::tr("国际 TLS · PQC", "Standard TLS · PQC")
                  : LadybirdLang::tr("国际 TLS", "Standard TLS")));
    details += field_row("SHA-256 fingerprint", qstring_from_ak_string(element.fingerprint_sha256));
    details += "</table>";

    if (m_certificate.errors != Requests::CertificateError::None)
        details += QStringLiteral("<p style=\"color: #d03030; font-weight: bold;\">This certificate was not trusted: %1</p>").arg(certificate_error_reasons(m_certificate.errors).toHtmlEscaped());

    m_details->setText(details);
}

void CertificateDialog::save_certificate(size_t index)
{
    if (index >= m_certificate.elements.size())
        return;
    auto const& element = m_certificate.elements[index];

    auto path = QFileDialog::getSaveFileName(this, "Save certificate", QStringLiteral("certificate.pem"), "Certificates (*.pem *.crt);;All files (*)");
    if (path.isEmpty())
        return;

    auto file = Core::File::open(ByteString(path.toUtf8().constData()), Core::File::OpenMode::Write);
    if (file.is_error()) {
        auto message = ByteString::formatted("{}", file.error());
        show_notice_dialog(this, "Site certificate", "Could not save certificate", qstring_from_ak_string(message));
        return;
    }
    // NB: The PEM that the RequestServer captured is what OpenSSL encoded, so what is saved is what was presented.
    auto const written = file.value()->write_until_depleted(element.pem.bytes());
    if (written.is_error()) {
        auto message = ByteString::formatted("{}", written.error());
        show_notice_dialog(this, "Site certificate", "Could not save certificate", qstring_from_ak_string(message));
    }
}

}
