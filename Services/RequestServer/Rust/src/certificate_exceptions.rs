/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

//! The UI process grants exceptions for user-trusted certificates that fail verification. Each is limited to one host
//! and port and to the errors the user reviewed, and lasts for this process's lifetime.

use std::collections::HashMap;
use std::sync::{LazyLock, Mutex, MutexGuard, PoisonError};

use crate::ipc_types::Requests_CertificateError;

/// The errors a certificate is trusted in spite of.
struct TrustedCertificate {
    errors: Requests_CertificateError,
    error_details: String,
}

/// The trusted certificates of a host and port, by fingerprint.
type TrustedCertificates = HashMap<String, TrustedCertificate>;

// NB: Only the service's one thread touches the exceptions, from its tasks and from the callbacks OpenSSL calls on
//     it. The lock exists to make the static sound, and is never held across a call into OpenSSL.
static CERTIFICATE_EXCEPTIONS: LazyLock<Mutex<HashMap<String, TrustedCertificates>>> = LazyLock::new(Mutex::default);

fn certificate_exceptions() -> MutexGuard<'static, HashMap<String, TrustedCertificates>> {
    CERTIFICATE_EXCEPTIONS.lock().unwrap_or_else(PoisonError::into_inner)
}


/// Temporary debug logging for the certificate exception flow (file appends, ignored on error).
pub(crate) fn debug_log(msg: &str) {
    use std::io::Write as _;
    // Must live inside the sandbox-granted disk cache directory; anywhere else the write fails.
    let path = std::env::var("LADYBIRD_NTLS_CACHE_FILE")
        .map(|cache| format!("{cache}.log"))
        .unwrap_or_else(|_| "C:/work/tools/_setup/ntls_debug.log".to_string());
    if let Ok(mut file) = std::fs::OpenOptions::new()
        .append(true)
        .create(true)
        .open(path)
    {
        let _ = writeln!(file, "{msg}");
    }
}

fn exception_key(host: &str, port: u16) -> String {
    format!("{host}:{port}")
}

pub fn add_certificate_exception(
    host: &str,
    port: u16,
    fingerprint: String,
    errors: Requests_CertificateError,
    error_details: String,
) {
    if fingerprint.is_empty() {
        return;
    }
    debug_log(&format!(
        "ADD-EXCEPTION host={host}:{port} fp={fingerprint} errors={errors:?} details={error_details}"
    ));
    // Unpause TLCP probing for this host right away, so the next connection probes (and, with
    // the exception now stored, is accepted) instead of waiting out the failure pause.
    use std::ffi::CString;
    unsafe extern "C" {
        fn curl_ntls_ip_probe_allow(hostname: *const std::ffi::c_char);
    }
    if let Ok(hostname) = CString::new(host) {
        unsafe { curl_ntls_ip_probe_allow(hostname.as_ptr()) };
    }
    // The latest review covers all current errors and replaces earlier approvals.
    certificate_exceptions()
        .entry(exception_key(host, port))
        .or_default()
        .insert(fingerprint, TrustedCertificate { errors, error_details });
    // A host whose certificate the user trusted is very likely a GM (TLCP) one: hint the NTLS
    // probe cache in the curl patch, which merges the file on its next lookup.
    remember_host_as_gm(host);
}

/// Appends `host gm` to the NTLS probe cache, if the cache is enabled and the host is a named
/// one (IP literals change owners, so the curl patch never caches them).
fn remember_host_as_gm(host: &str) {
    if host.contains(':') || host.bytes().all(|b| b.is_ascii_digit() || b == b'.') {
        return;
    }
    let Ok(cache_path) = std::env::var("LADYBIRD_NTLS_CACHE_FILE") else {
        return;
    };
    let existing = std::fs::read_to_string(&cache_path).unwrap_or_default();
    if existing
        .lines()
        .any(|line| line.split(' ').next() == Some(host))
    {
        return;
    }
    use std::io::Write as _;
    if let Ok(mut file) = std::fs::OpenOptions::new().append(true).create(true).open(&cache_path) {
        let _ = writeln!(file, "{host} gm # trusted");
    }
}

pub fn has_certificate_exception(
    host: &str,
    port: u16,
    fingerprint: &str,
    errors: Requests_CertificateError,
    error_details: &str,
) -> bool {
    if fingerprint.is_empty() {
        return false;
    }
    let exceptions = certificate_exceptions();
    let Some(trusted) = exceptions
        .get(&exception_key(host, port))
        .and_then(|trusted_certificates| trusted_certificates.get(fingerprint))
    else {
        debug_log(&format!(
            "CHECK-EXCEPTION host={host}:{port} fp={fingerprint} errors={errors:?} -> NO-ENTRY details={error_details}"
        ));
        return false;
    };
    // A certificate that has since begun to fail for another reason goes back to the user.
    if !errors.difference(trusted.errors).is_none() {
        let stored = format!("{:?}", trusted.errors);
        debug_log(&format!(
            "CHECK-EXCEPTION host={host}:{port} fp={fingerprint} -> ERRORS-MISMATCH have={errors:?} stored={stored}"
        ));
        return false;
    }
    debug_log(&format!("CHECK-EXCEPTION host={host}:{port} fp={fingerprint} -> MATCH"));
    // Descriptions distinguish errors sharing the Other flag.
    !errors.has_flag(Requests_CertificateError::OTHER) || error_details == trusted.error_details
}

/// Whether the user trusted a certificate with this exact fingerprint for the host and port,
/// regardless of which verification errors it was accepted in spite of.
pub fn has_exception_for(host: &str, port: u16, fingerprint: &str) -> bool {
    certificate_exceptions()
        .get(&exception_key(host, port))
        .is_some_and(|trusted_certificates| trusted_certificates.contains_key(fingerprint))
}

pub fn has_any_certificate_exception(host: &str, port: u16) -> bool {
    certificate_exceptions().contains_key(&exception_key(host, port))
}
