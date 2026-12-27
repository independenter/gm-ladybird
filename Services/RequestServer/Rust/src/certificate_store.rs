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

// A site's certificates, its leaf first, and the errors for which its last verification was refused.
struct CapturedChain {
    certificates: Vec<Vec<u8>>,
    errors: Requests_CertificateError,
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
pub fn store_chain(host: &str, port: u16, certificates: Vec<Vec<u8>>, errors: Requests_CertificateError) {
    if certificates.is_empty() {
        return;
    }
    chains().insert(key(host, port), CapturedChain { certificates, errors });
}

/// The chain that the site at host:port presented last, its leaf first, and why it was not trusted.
pub fn chain_for(host: &str, port: u16) -> Option<(Vec<Vec<u8>>, Requests_CertificateError)> {
    chains()
        .get(&key(host, port))
        .map(|captured| (captured.certificates.clone(), captured.errors))
}
