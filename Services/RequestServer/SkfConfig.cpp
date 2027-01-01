/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <RequestServer/SkfConfig.h>

#include <AK/ByteString.h>
#include <AK/String.h>
#include <LibCore/Environment.h>
#include <LibCore/File.h>
#include <dlfcn.h>
#include <string.h>

namespace RequestServer {

static ByteString skf_config_path()
{
    auto config_home = Core::Environment::get("XDG_CONFIG_HOME"sv);
    auto home = ByteString::formatted("{}/.config", Core::Environment::get("HOME"sv).value_or("/root"sv));
    return ByteString::formatted("{}/Ladybird/skf.conf", config_home.has_value() ? ByteString { *config_home } : home);
}

SkfConfig read_skf_config()
{
    SkfConfig config;
    auto file = Core::File::open(skf_config_path(), Core::File::OpenMode::Read);
    if (file.is_error())
        return config;
    auto contents = file.value()->read_until_eof();
    if (contents.is_error())
        return config;
    for (auto line_view : StringView { contents.value().bytes() }.split_view('\n')) {
        auto line = line_view.trim_whitespace();
        if (line.is_empty() || line.starts_with('#'))
            continue;
        auto equals = line.find('=');
        if (!equals.has_value())
            continue;
        auto key = line.substring_view(0, *equals).trim_whitespace();
        auto value = line.substring_view(*equals + 1).trim_whitespace();
        if (key == "library"sv)
            config.libraries.append(value);
        else if (key == "pin"sv)
            config.pin = value;
        else if (key == "ca_file"sv)
            config.ca_file = value;
        else if (key == "store"sv)
            config.store = value;
        else if (key == "host"sv)
            config.host = value;
        else if (key == "port"sv)
            config.port = value;
        else if (key == "client_cert"sv)
            config.client_cert = value;
    }
    return config;
}

ByteString probe_skf_library(ByteString const& library)
{
    using ProbeFn = int (*)(char const*, char*, size_t);

    auto bridge_env = Core::Environment::get("LADYBIRD_SKF_BRIDGE"sv);
    ByteString bridge = bridge_env.has_value() ? ByteString { *bridge_env } : ByteString { "libskfbridge.so"sv };
    // SAFETY: Opens the bridge library that this deployment ships; the path comes from the
    //         environment. RTLD_NOW | RTLD_LOCAL.
    auto* handle = dlopen(bridge.characters(), 2);
    if (!handle)
        return ByteString::formatted("桥接库不可用: {}", dlerror());
    // SAFETY: The symbol is the bridge's own export.
    auto* probe = reinterpret_cast<ProbeFn>(dlsym(handle, "skfbridge_probe"));
    if (!probe)
        return "桥接库没有 skfbridge_probe"sv;

    char err[512] = { 0 };
    if (probe(library.characters(), err, sizeof(err)) != 0)
        return err;
    return {};
}

}
