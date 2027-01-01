/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/AllOf.h>
#include <AK/CharacterTypes.h>
#include <AK/String.h>
#include <LibCore/DirIterator.h>
#include <LibCore/Environment.h>
#include <LibCore/System.h>
#include <LibSandbox/Sandbox.h>
#include <LibSandbox/Seccomp.h>
#include <RequestServer/Sandbox.h>
#include <RequestServer/SandboxPolicy.h>
#include <curl/curl.h>
#include <openssl/conf.h>
#include <openssl/crypto.h>
#include <openssl/x509.h>
#include <string.h>
#include <sys/stat.h>

namespace RequestServer {

// The links are named after eight hexadecimal digits of the hash and a decimal counter, such as 002c0b4f.0.
static bool is_certificate_hash_link_name(StringView name)
{
    if (name.length() < 10 || name[8] != '.')
        return false;
    return all_of(name.substring_view(0, 8), is_ascii_hex_digit) && all_of(name.substring_view(9), is_ascii_digit);
}

// OpenSSL looks certificates up in a directory through links named after a hash of their subject, and distributions
// point those links at files that live elsewhere, such as /usr/share/ca-certificates. A rule on the directory doesn't
// reach those files, so grant each of them as well.
static ErrorOr<void> add_certificate_directory(Vector<Sandbox::PathRule>& paths, StringView directory)
{
    // OpenSSL skips the directories in a list that it can't read, so one of those must not keep the sandbox from
    // applying.
    if (auto metadata = Core::System::stat(directory); metadata.is_error() || !S_ISDIR(metadata.value().st_mode))
        return {};

    // Nothing is added for a directory that an earlier list already named.
    auto rule_count = paths.size();
    TRY(Sandbox::add_path_if_exists(paths, directory, Sandbox::PathRule::Access::ReadOnly));
    if (paths.size() == rule_count)
        return {};

    Core::DirIterator iterator { directory.to_byte_string(), Core::DirIterator::SkipParentAndBaseDir };
    while (iterator.has_next()) {
        auto entry = iterator.next();
        if (entry->type != Core::DirectoryEntry::Type::SymbolicLink && entry->type != Core::DirectoryEntry::Type::Unknown)
            continue;
        if (!is_certificate_hash_link_name(entry->name))
            continue;
        auto link = ByteString::formatted("{}/{}", directory, entry->name);

        // A link to a directory would grant everything below it, and a certificate is always a file.
        auto target_metadata = Core::System::stat(link);
        if (target_metadata.is_error() || !S_ISREG(target_metadata.value().st_mode))
            continue;

        // The rule is bound to whatever the link resolves to when the sandbox opens it.
        TRY(Sandbox::add_path_if_exists(paths, link, Sandbox::PathRule::Access::ReadOnly));
    }

    return {};
}

// OpenSSL and libcurl both accept a list of certificate directories separated by colons.
static ErrorOr<void> add_certificate_directories(Vector<Sandbox::PathRule>& paths, StringView directories)
{
    for (auto directory : directories.split_view(':'))
        TRY(add_certificate_directory(paths, directory));
    return {};
}

// The SKF (GM/T 0016) library resolves its dependencies (libgmssl.so.3 and friends) through its
// own runpath, and Landlock only grants what is named here. Parse ldd (safe to run: this happens
// before the seccomp policy installs) and grant each dependency directory outside the system
// library paths.
static void add_skf_library_dependencies(Vector<Sandbox::PathRule>& paths, StringView library)
{
    auto command = ByteString::formatted("ldd {}", library);
    FILE* pipe = popen(command.characters(), "r");
    if (!pipe)
        return;
    char line[1024];
    while (fgets(line, sizeof(line), pipe)) {
        StringView view { line, strlen(line) };
        auto arrow = view.find(" => "sv);
        if (!arrow.has_value())
            continue;
        auto start = arrow.value() + 4;
        if (start >= view.length() || view[start] != '/')
            continue;
        // Search after the arrow: find_any_of scans from the string head, and the spaces inside
        // " => " would otherwise produce a negative length.
        auto tail = view.substring_view(start);
        auto end = start + tail.find_any_of(" ("sv).value_or(tail.length());
        auto path = view.substring_view(start, end - start);
        auto slash = path.find_last('/');
        if (!slash.has_value())
            continue;
        auto directory = path.substring_view(0, slash.value());
        // Libraries that the process has already loaded are reused; granting the directory anyway
        // would widen the sandbox for nothing.
        if (directory.is_empty() || directory == "/lib"sv || directory == "/lib64"sv
            || directory.starts_with("/usr/lib"sv) || directory.starts_with("/lib/x86_64"sv))
            continue;
        Sandbox::add_path_if_exists(paths, directory, Sandbox::PathRule::Access::ReadOnly).release_value();
    }
    pclose(pipe);
}

// Landlock binds to inodes. Open each bundle path to grant its symlink target, including targets outside /etc/ssl.
static ErrorOr<void> add_certificate_store_paths(Vector<Sandbox::PathRule>& paths)
{
    // OpenSSL may load OPENSSL_CONF during initialization.
    if (auto* config_file = CONF_get1_default_config_file()) {
        auto result = Sandbox::add_path_if_exists(paths, StringView { config_file, strlen(config_file) }, Sandbox::PathRule::Access::ReadOnly);
        OPENSSL_free(config_file);
        TRY(result);
    }

    if (auto const* version_info = curl_version_info(CURLVERSION_NOW)) {
        if (version_info->cainfo)
            TRY(Sandbox::add_path_if_exists(paths, ByteString { version_info->cainfo }, Sandbox::PathRule::Access::ReadOnly));
        if (version_info->capath)
            TRY(add_certificate_directories(paths, StringView { version_info->capath, strlen(version_info->capath) }));
    }

    // libcurl is built with CURL_CA_FALLBACK, so OpenSSL's default store is consulted when no bundle is set.
    TRY(Sandbox::add_path_if_exists(paths, ByteString { X509_get_default_cert_file() }, Sandbox::PathRule::Access::ReadOnly));
    auto const* default_certificate_directory = X509_get_default_cert_dir();
    TRY(add_certificate_directories(paths, StringView { default_certificate_directory, strlen(default_certificate_directory) }));

    auto const* certificate_file_variable = X509_get_default_cert_file_env();
    if (auto value = Core::Environment::get(StringView { certificate_file_variable, strlen(certificate_file_variable) }); value.has_value() && !value->is_empty())
        TRY(Sandbox::add_path_if_exists(paths, *value, Sandbox::PathRule::Access::ReadOnly));

    auto const* certificate_directory_variable = X509_get_default_cert_dir_env();
    if (auto value = Core::Environment::get(StringView { certificate_directory_variable, strlen(certificate_directory_variable) }); value.has_value())
        TRY(add_certificate_directories(paths, *value));

    return {};
}

ErrorOr<void> apply_sandbox(StringView, Vector<ByteString> const& certificates, Vector<ByteString> const& substituted_files, Optional<StringView> disk_cache_directory)
{
    TRY(Sandbox::install_no_new_privileges());
    TRY(Sandbox::configure_runtime());

    Vector<Sandbox::PathRule> paths;

    TRY(add_certificate_store_paths(paths));

    // The SKF (GM/T 0016) configuration that about:settings saved; the environment that the main
    // function derives from it is what the rules below actually read.
    {
        auto config_home = Core::Environment::get("XDG_CONFIG_HOME"sv);
        auto home = ByteString::formatted("{}/.config", Core::Environment::get("HOME"sv).value_or("/root"sv));
        auto path = ByteString::formatted("{}/Ladybird/skf.conf", config_home.has_value() ? ByteString { *config_home } : home);
        TRY(Sandbox::add_path_if_exists(paths, path, Sandbox::PathRule::Access::ReadOnly));
    }
    // The process that launched RequestServer resolves names with the system resolver for it, so none of the files that
    // the system resolver reads, like /etc/resolv.conf, are needed here.

    // The certificates that this process was told of, the files that it answers requests from, and its disk cache.
    auto shared_policy = sandbox_policy(certificates, substituted_files, disk_cache_directory);
    for (auto const& path : shared_policy.paths)
        TRY(Sandbox::add_path_if_exists(paths, path.path, path.access));

    // The SKF (GM/T 0016) client certificate bridge: dlopen the bridge and the Ukey-provided SKF
    // library, and give the soft-Ukey store read/write access. Without the feature's environment
    // variables nothing is granted beyond the rules above.
    auto skf_library = Core::Environment::get("LADYBIRD_SKF_LIBRARY"sv);
    auto skf_bridge = Core::Environment::get("LADYBIRD_SKF_BRIDGE"sv);
    auto skf_store = Core::Environment::get("LADYBIRD_SKF_STORE"sv);
    auto add_parent_directory = [](Vector<Sandbox::PathRule>& target, StringView file) -> ErrorOr<void> {
        auto slash = file.find_last('/');
        if (!slash.has_value())
            return {};
        return Sandbox::add_path_if_exists(target, file.substring_view(0, *slash), Sandbox::PathRule::Access::ReadOnly);
    };
    if (skf_library.has_value() && !skf_library->is_empty()) {
        TRY(Sandbox::add_path_if_exists(paths, *skf_library, Sandbox::PathRule::Access::ReadOnly));
        // The SKF library usually brings its own helper libraries in its directory.
        TRY(add_parent_directory(paths, *skf_library));
        add_skf_library_dependencies(paths, *skf_library);
    }
    if (skf_bridge.has_value() && !skf_bridge->is_empty())
        TRY(Sandbox::add_path_if_exists(paths, *skf_bridge, Sandbox::PathRule::Access::ReadOnly));
    if (skf_store.has_value() && !skf_store->is_empty())
        TRY(Sandbox::add_path_if_exists(paths, *skf_store, Sandbox::PathRule::Access::ReadWrite));
    // The signing chain the bridge appends to the client certificate (extra chain up to the root).
    if (auto skf_ca_file = Core::Environment::get("LADYBIRD_SKF_CA_FILE"sv);
        skf_ca_file.has_value() && !skf_ca_file->is_empty())
        TRY(Sandbox::add_path_if_exists(paths, *skf_ca_file, Sandbox::PathRule::Access::ReadOnly));
    // A remote-Ukey SKF library persists its UKSEC-1 client identity next to the service
    // configuration (certificate + private key half). Both are the deployment's own files.
    for (auto env_name : Array { "UKEY_SKF_CLIENT_CERT"sv, "UKEY_SKF_CLIENT_KEY"sv }) {
        if (auto path = Core::Environment::get(env_name); path.has_value() && !path->is_empty()) {
            TRY(Sandbox::add_path_if_exists(paths, *path, Sandbox::PathRule::Access::ReadWrite));
            TRY(Sandbox::add_path_if_exists(paths, ByteString::formatted("{}.key", *path),
                Sandbox::PathRule::Access::ReadWrite));
        }
    }

    TRY(Sandbox::restrict_filesystem(paths.span()));

    Sandbox::SeccompPolicy policy;
    policy.allow_readonly_file_opens();
    policy.allow_filesystem_metadata_queries();
    policy.allow_filesystem_writes();
    policy.allow_file_descriptor_operations();
    policy.allow_ipc();
    policy.allow_socket_pairs();
    policy.allow_network();
    policy.allow_common_runtime();
    TRY(policy.install());

    return {};
}

}
