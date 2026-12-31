/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <LibIPC/Decoder.h>
#include <LibIPC/Encoder.h>
#include <LibRequests/CertificateInfo.h>

namespace IPC {

template<>
ErrorOr<void> encode(Encoder& encoder, Requests::CertificateChainElement const& element)
{
    TRY(encoder.encode(element.subject));
    TRY(encoder.encode(element.issuer));
    TRY(encoder.encode(element.subject_alternative_names));
    TRY(encoder.encode(element.not_before));
    TRY(encoder.encode(element.not_after));
    TRY(encoder.encode(element.serial_number));
    TRY(encoder.encode(element.signature_algorithm));
    TRY(encoder.encode(element.fingerprint_sha256));
    TRY(encoder.encode(element.pem));
    return {};
}

template<>
ErrorOr<Requests::CertificateChainElement> decode(Decoder& decoder)
{
    auto subject = TRY(decoder.decode<ByteString>());
    auto issuer = TRY(decoder.decode<ByteString>());
    auto subject_alternative_names = TRY(decoder.decode<Vector<ByteString>>());
    auto not_before = TRY(decoder.decode<ByteString>());
    auto not_after = TRY(decoder.decode<ByteString>());
    auto serial_number = TRY(decoder.decode<ByteString>());
    auto signature_algorithm = TRY(decoder.decode<ByteString>());
    auto fingerprint_sha256 = TRY(decoder.decode<ByteString>());
    auto pem = TRY(decoder.decode<ByteString>());

    return Requests::CertificateChainElement {
        .subject = move(subject),
        .issuer = move(issuer),
        .subject_alternative_names = move(subject_alternative_names),
        .not_before = move(not_before),
        .not_after = move(not_after),
        .serial_number = move(serial_number),
        .signature_algorithm = move(signature_algorithm),
        .fingerprint_sha256 = move(fingerprint_sha256),
        .pem = move(pem),
    };
}

template<>
ErrorOr<void> encode(Encoder& encoder, Requests::CertificateInfo const& certificate)
{
    TRY(encoder.encode(certificate.host));
    TRY(encoder.encode(certificate.port));
    TRY(encoder.encode(certificate.errors));
    TRY(encoder.encode(certificate.is_ntls));
    TRY(encoder.encode(certificate.elements));
    TRY(encoder.encode(certificate.negotiated_group));
    return {};
}

template<>
ErrorOr<Requests::CertificateInfo> decode(Decoder& decoder)
{
    auto host = TRY(decoder.decode<ByteString>());
    auto port = TRY(decoder.decode<u16>());
    auto errors = TRY(decoder.decode<Requests::CertificateError>());
    auto is_ntls = TRY(decoder.decode<bool>());
    auto elements = TRY(decoder.decode<Vector<Requests::CertificateChainElement>>());
    auto negotiated_group = TRY(decoder.decode<ByteString>());

    return Requests::CertificateInfo {
        .host = move(host),
        .port = port,
        .errors = errors,
        .is_ntls = is_ntls,
        .elements = move(elements),
        .negotiated_group = move(negotiated_group),
    };
}

}
