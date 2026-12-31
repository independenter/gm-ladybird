/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

//! The certificate chains that sites presented, keyed by host and port, for the certificate viewer of the UI process,
//! along with the reasons why verification refused each chain.

use std::collections::HashMap;
use std::sync::{LazyLock, Mutex, MutexGuard, PoisonError};

use crate::ipc_types::Requests_CertificateError;

// A site's certificates, its leaf first, the errors for which its last verification was refused, and whether
// the connection was a TLCP/NTLS one.
struct CapturedChain {
    certificates: Vec<Vec<u8>>,
    errors: Requests_CertificateError,
    is_ntls: bool,
    negotiated_group: String,
}

// NB: Only the service's one thread touches this map, but the locks exist to make the static sound.
static CHAINS: LazyLock<Mutex<HashMap<String, CapturedChain>>> = LazyLock::new(Default::default);

fn chains() -> MutexGuard<'static, HashMap<String, CapturedChain>> {
    CHAINS.lock().unwrap_or_else(PoisonError::into_inner)
}

fn key(host: &str, port: u16) -> String {
    format!("{host}:{port}")
}

/// Remembers the chain that the site at host:port presented, and why it was not trusted, replacing any earlier one.
pub fn store_chain(
    host: &str,
    port: u16,
    certificates: Vec<Vec<u8>>,
    errors: Requests_CertificateError,
    is_ntls: bool,
    negotiated_group: &str,
) {
    if certificates.is_empty() {
        return;
    }
    chains().insert(key(host, port), CapturedChain { certificates, errors, is_ntls, negotiated_group: negotiated_group.to_owned() });
}

/// The chain that the site at host:port presented last, its leaf first, why it was not trusted, and whether
/// the connection was a TLCP/NTLS one.
pub fn chain_for(host: &str, port: u16) -> Option<(Vec<Vec<u8>>, Requests_CertificateError, bool, String)> {
    chains()
        .get(&key(host, port))
        .map(|captured| (captured.certificates.clone(), captured.errors, captured.is_ntls, captured.negotiated_group.clone()))
}
