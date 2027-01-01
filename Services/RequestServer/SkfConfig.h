/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/ByteString.h>
#include <AK/Vector.h>

namespace RequestServer {

// The SKF (GM/T 0016) client-certificate configuration that about:settings saves to
// ~/.config/Ladybird/skf.conf. Several libraries may be listed; the first one that answers a
// health check serves the client certificates. The application and the container are not
// configured: the library enumerates them itself (a remote Ukey service has its own fixed ones).
struct SkfConfig {
    Vector<ByteString> libraries;
    ByteString pin;
    ByteString ca_file;
    // Optional: only a library that stores its own data locally (the soft Ukey) needs it; a
    // remote Ukey service does not.
    ByteString store;
    // Optional: where a remote-Ukey SKF library reaches its service (it reads these from the
    // UKEY_SKF_HOST / UKEY_SKF_PORT environment variables).
    ByteString host;
    ByteString port;
    // Optional: persisted UKSEC-1 client identity for the remote library (certificate, and the
    // matching private key; the library derives the key path from the certificate path).
    ByteString client_cert;
};

SkfConfig read_skf_config();

// Empty result means the library's device answered the GM/T 0016 health check; otherwise the
// reason it did not.
ByteString probe_skf_library(ByteString const& library);

}
