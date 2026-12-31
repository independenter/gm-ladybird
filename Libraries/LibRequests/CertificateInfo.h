/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/ByteString.h>
#include <AK/Vector.h>
#include <LibIPC/Forward.h>
#include <LibRequests/CertificateError.h>

namespace Requests {

// One certificate of a site's certificate chain, with the fields that a certificate viewer shows.
// The PEM is the DER wrapped in the standard armor, ready to save.
struct CertificateChainElement {
    ByteString subject;
    ByteString issuer;
    Vector<ByteString> subject_alternative_names;
    ByteString not_before;
    ByteString not_after;
    ByteString serial_number;
    ByteString signature_algorithm;
    ByteString fingerprint_sha256;
    ByteString pem;
};

// The certificate chain that a site presented, its leaf first, the reasons why it was not trusted
// (None for a chain that verified), and whether the connection was a TLCP/NTLS (national) one.
struct CertificateInfo {
    ByteString host;
    u16 port {};
    CertificateError errors { CertificateError::None };
    bool is_ntls { false };
    Vector<CertificateChainElement> elements;
    // The negotiated key-exchange group ("x25519mlkem768" and friends name a post-quantum one).
    ByteString negotiated_group;
};

}

namespace IPC {
template<>
ErrorOr<void> encode(Encoder&, Requests::CertificateChainElement const&);
template<>
ErrorOr<Requests::CertificateChainElement> decode(Decoder&);
template<>
ErrorOr<void> encode(Encoder&, Requests::CertificateInfo const&);
template<>
ErrorOr<Requests::CertificateInfo> decode(Decoder&);
}
