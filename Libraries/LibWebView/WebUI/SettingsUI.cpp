/*
 * Copyright (c) 2025-2026, Tim Flynn <trflynn89@ladybird.org>
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/JsonArray.h>
#include <AK/JsonObject.h>
#include <LibCore/BrowserVersion.h>
#include <LibCore/Directory.h>
#include <LibCore/File.h>
#include <LibCore/Environment.h>
#include <LibCore/System.h>
#include <AK/LexicalPath.h>
#include <dlfcn.h>
#include <LibCore/EventLoop.h>
#include <LibCore/GeolocationProvider.h>
#include <LibCore/Promise.h>
#include <LibRequests/RequestControlClient.h>
#include <LibURL/Parser.h>
#include <LibWebView/Application.h>
#include <LibWebView/BrowsingSession.h>
#include <LibWebView/CrashReport.h>
#include <LibWebView/CrashReportStore.h>
#include <LibWebView/DefaultBrowser.h>
#include <LibWebView/Passkeys.h>
#include <LibWebView/PermissionManager.h>
#include <LibWebView/RequestServerManager.h>
#include <LibWebView/StringFFI.h>
#include <LibWebView/WebUI/SettingsUI.h>

namespace WebView {

using Event = FFI::SettingsPageEvent::Tag;

SettingsUISitePermissionsObserver::SettingsUISitePermissionsObserver(SettingsUI& settings_ui)
    : m_settings_ui(settings_ui)
    , m_manager(*Application::default_session().permission_manager)
{
    m_manager->register_observer(*this);
}

// The settings page can outlive the browsing session at shutdown.
SettingsUISitePermissionsObserver::~SettingsUISitePermissionsObserver()
{
    if (auto* manager = m_manager.ptr())
        manager->unregister_observer(*this);
}

void SettingsUISitePermissionsObserver::permissions_changed(PermissionManager const&)
{
    m_settings_ui.broadcast_settings_change();
}

SettingsUI::~SettingsUI()
{
    if (m_page)
        FFI::webview_settings_page_destroy(m_page);
}

static ByteString skf_config_path()
{
    auto config_home = Core::Environment::get("XDG_CONFIG_HOME"sv);
    auto home = ByteString::formatted("{}/.config", Core::Environment::get("HOME"sv).value_or("/root"sv));
    return ByteString::formatted("{}/Ladybird/skf.conf", config_home.has_value() ? ByteString { *config_home } : home);
}

// The SKF (GM/T 0016) configuration that the settings page edits; see RequestServer's SkfConfig
// for the reader that turns it into the LADYBIRD_SKF_* environment.
struct SkfSettings {
    Vector<ByteString> libraries;
    ByteString pin;
    ByteString ca_file;
    ByteString store;
};

static SkfSettings read_skf_settings()
{
    SkfSettings settings;
    auto file = Core::File::open(skf_config_path(), Core::File::OpenMode::Read);
    if (file.is_error())
        return settings;
    auto contents = file.value()->read_until_eof();
    if (contents.is_error())
        return settings;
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
            settings.libraries.append(value);
        else if (key == "pin"sv)
            settings.pin = value;
        else if (key == "ca_file"sv)
            settings.ca_file = value;
        else if (key == "store"sv)
            settings.store = value;
    }
    return settings;
}

static ErrorOr<void> write_skf_settings(SkfSettings const& settings)
{
    StringBuilder builder;
    builder.append("# SKF (GM/T 0016) client-certificate configuration; edited by about:settings.\n"sv);
    for (auto const& library : settings.libraries)
        builder.append(ByteString::formatted("library={}\n", library));
    if (!settings.pin.is_empty())
        builder.append(ByteString::formatted("pin={}\n", settings.pin));
    if (!settings.ca_file.is_empty())
        builder.append(ByteString::formatted("ca_file={}\n", settings.ca_file));
    if (!settings.store.is_empty())
        builder.append(ByteString::formatted("store={}\n", settings.store));

    auto path = skf_config_path();
    TRY(Core::System::mkdir(ByteString::formatted("{}/Ladybird", LexicalPath { path }.parent().string()), 0755));
    auto file = TRY(Core::File::open(path, Core::File::OpenMode::Write | Core::File::OpenMode::Truncate));
    TRY(file->write_until_depleted(builder.string_view().bytes()));
    return {};
}

// The GM/T 0016 health check runs in this (settings) process: load the bridge and let it connect
// to the library's device. Empty result means healthy.
static ByteString probe_skf_library(ByteString const& library)
{
    using ProbeFn = int (*)(char const*, char*, size_t);

    auto bridge_env = Core::Environment::get("LADYBIRD_SKF_BRIDGE"sv);
    ByteString bridge = bridge_env.has_value() ? ByteString { *bridge_env } : ByteString { "libskfbridge.so"sv };
    // SAFETY: The bridge path comes from the deployment environment. RTLD_NOW | RTLD_LOCAL.
    auto* handle = dlopen(bridge.characters(), 2);
    if (!handle)
        return ByteString::formatted("桥接库不可用: {}", dlerror());
    // SAFETY: The symbol is the bridge's own export.
    auto* probe = reinterpret_cast<ProbeFn>(dlsym(handle, "skfbridge_probe"));
    if (!probe)
        return ByteString { "桥接库没有 skfbridge_probe"sv };

    char err[512] = { 0 };
    if (probe(library.characters(), err, sizeof(err)) != 0)
        return err;
    return {};
}

void SettingsUI::register_interfaces()
{
    m_page = FFI::webview_settings_page_create(host() == "welcome"sv);
    m_site_permissions_observer = make<SettingsUISitePermissionsObserver>(*this);

    register_interface("getSkfConfig"sv, [this](JsonValue const&) {
        auto settings = read_skf_settings();
        auto libraries = JsonArray {};
        for (auto const& library : settings.libraries)
            libraries.must_append(JsonValue { MUST(String::from_byte_string(library)) });
        // The saved PIN stays in the file; the page only learns that there is one.
        auto config = JsonObject {};
        config.set("libraries"sv, move(libraries));
        config.set("pinSaved"sv, !settings.pin.is_empty());
        config.set("caFile"sv, MUST(String::from_byte_string(settings.ca_file)));
        async_send_message("skfConfig"sv, move(config));
    });

    register_interface("setSkfConfig"sv, [this](JsonValue const& data) {
        auto const& object = data.as_object();
        SkfSettings settings;
        if (auto libraries = object.get_array("libraries"sv); libraries.has_value()) {
            for (auto const& library : libraries->values())
                settings.libraries.append(library.as_string().to_byte_string());
        }
        auto pin = object.get_string("pin"sv);
        if (object.get_bool("savePin"sv) == true && pin.has_value() && !pin->is_empty())
            settings.pin = pin->to_byte_string();
        if (auto ca_file = object.get_string("caFile"sv); ca_file.has_value())
            settings.ca_file = ca_file->to_byte_string();

        ByteString error;
        if (auto result = write_skf_settings(settings); result.is_error())
            error = ByteString::formatted("{}", result.error());

        // Remember the entered PIN for this session even when it is not saved to disk.
        if (error.is_empty() && settings.pin.is_empty() && pin.has_value() && !pin->is_empty())
            MUST(Core::Environment::set("LADYBIRD_SKF_PIN"sv, *pin, Core::Environment::Overwrite::Yes));

        auto saved = JsonObject {};
        saved.set("error"sv, MUST(String::from_byte_string(error)));
        async_send_message("skfConfigSaved"sv, move(saved));
    });

    register_interface("probeSkfLibrary"sv, [this](JsonValue const& data) {
        auto library_value = data.as_object().get_string("library"sv);
        auto library = library_value.has_value() ? ByteString { *library_value } : ByteString { "libskfbridge.so"sv };
        auto error = probe_skf_library(library);
        auto result = JsonObject {};
        result.set("library"sv, MUST(String::from_byte_string(library)));
        result.set("healthy"sv, error.is_empty());
        result.set("error"sv, MUST(String::from_byte_string(error)));
        async_send_message("skfProbeResult"sv, move(result));
    });
}

void SettingsUI::received_message(String name, JsonValue data)
{
    // Messages for the common interfaces registered by the WebUI base (e.g. getUiLanguage).
    if (handles_common_message(name))
        return WebUI::received_message(move(name), move(data));
    if (!has_client())
        return;
    auto json = data.serialized();
    receive_event({ .tag = Event::Message, .message = { .name = ffi_bytes(name), .data = ffi_bytes(json) } });
}

void SettingsUI::broadcast_settings_change()
{
    if (m_settings_change_scheduled)
        return;
    m_settings_change_scheduled = true;

    // Defer to allow the current handler to finish, including any downloads started after changing a setting.
    Core::deferred_invoke([weak_this = make_weak_ptr<SettingsUI>()] {
        if (auto self = weak_this.strong_ref()) {
            self->m_settings_change_scheduled = false;
            self->receive_event({ Event::Changed, {} });
        }
    });
}

void SettingsUI::crash_reports_changed()
{
    if (has_client())
        receive_event({ .tag = Event::CrashReportsWaiting, .crash_reports_waiting = { CrashReportOutbox::the().waiting_report_count() } });
}

void SettingsUI::receive_event(FFI::SettingsPageEvent const& event)
{
    auto& application = Application::the();
    FFI::BrowserFacts facts {
        .is_final_release = BROWSER_IS_FINAL_RELEASE,
        .supports_system_menu_bar = application.supports_system_menu_bar(),
        .supports_primary_paste = application.supports_clipboard_type(Application::ClipboardType::Selection),
        .supports_vertical_tabs = application.supports_vertical_tabs(),
        .supports_client_side_window_decorations = application.supports_client_side_window_decorations(),
        .supports_geolocation = Core::GeolocationProvider::is_available(),
        .autoplay_is_forcibly_enabled = Application::web_content_options().enable_autoplay == EnableAutoplay::Yes,
        .content_blocker_lists_are_updating = application.content_blocker_list_update_in_progress(),
        .default_browser = static_cast<FFI::DefaultBrowserStatus>(application.default_browser().status()),
    };
    auto& settings = Application::settings();
    Vector<FFI::ListUpdateTime> update_times;
    for (auto const& list : settings.content_blocker_lists()) {
        auto time = application.content_blocker_list_last_updated_at(list.identifier);
        update_times.append({ .is_known = time.has_value(), .milliseconds_since_epoch = time.has_value() ? time->milliseconds_since_epoch() : 0 });
    }
    auto const& permissions = Application::default_session().permission_manager->store_for_page({});
    FFI::webview_settings_page_receive(m_page, &event, &settings.settings_for_page({}), &permissions, facts, update_times.data(), update_times.size());

    // An action can lead to this page being closed.
    NonnullRefPtr protector { *this };
    while (true) {
        auto action = FFI::webview_settings_page_next_action(m_page);
        if (action.tag == FFI::SettingsPageAction::Tag::Nothing)
            break;
        perform_action(action);
    }
}

// NB: The text of the action goes away with the next event.
void SettingsUI::perform_action(FFI::SettingsPageAction const& action)
{
    using Tag = FFI::SettingsPageAction::Tag;

    auto& application = Application::the();
    auto since = [](i64 milliseconds) {
        return milliseconds == NumericLimits<i64>::min() ? UnixDateTime::earliest() : UnixDateTime::from_milliseconds_since_epoch(milliseconds);
    };

    switch (action.tag) {
    case Tag::Nothing:
        break;
    case Tag::SendMessage:
        async_send_message(MUST(String::from_utf8(string_view(action.send_message.name))), MUST(JsonValue::from_string(string_view(action.send_message.data))));
        break;
    case Tag::DidChangeSettings:
        Application::settings().did_change(action.did_change_settings._0);
        break;
    case Tag::SetSiteDecision: {
        auto const& site = action.set_site_decision;
        auto decision = site.has_decision ? static_cast<PermissionDecision>(site.decision) : Optional<PermissionDecision> {};
        auto origin = URL::Parser::basic_parse(string_view(site.origin)).release_value().origin();
        Application::default_session().permission_manager->set_decision(static_cast<Web::Permissions::PermissionName>(site.permission), origin, decision);
        break;
    }
    case Tag::DownloadContentBlockerListIfNeeded:
        application.download_content_blocker_list_if_needed({}, string_view(action.download_content_blocker_list_if_needed._0));
        break;
    case Tag::UpdateContentBlockerLists:
        application.update_content_blocker_lists({});
        broadcast_settings_change();
        break;
    case Tag::RemoveContentBlockerList:
        application.remove_content_blocker_list({}, string_view(action.remove_content_blocker_list._0));
        break;
    case Tag::ImportContentBlockerList: {
        auto name = MUST(String::from_utf8(string_view(action.import_content_blocker_list.name)));
        auto result = application.import_local_content_blocker_list(name, MUST(String::from_utf8(string_view(action.import_content_blocker_list.contents))));
        auto error = result.is_error() ? ByteString::formatted("{}", result.error()) : ByteString {};
        receive_event({ .tag = Event::ImportedContentBlockerList, .imported_content_blocker_list = { .name = ffi_bytes(name), .error = ffi_bytes(error) } });
        break;
    }
    case Tag::MakeDefaultBrowser:
        application.default_browser().make_default([weak_this = make_weak_ptr<SettingsUI>()](MakeDefaultBrowserResult const& result) {
            auto message = result.system_message.value_or({});
            if (auto self = weak_this.strong_ref())
                self->receive_event({ .tag = Event::MadeDefaultBrowser, .made_default_browser = { .failed = result.failed, .system_message = ffi_bytes(message) } });
        });
        break;
    case Tag::CountWaitingCrashReports:
        crash_reports_changed();
        break;
    case Tag::ShowCrashReportsFolder: {
        auto folder = !CrashReport::is_supported()                ? FFI::CrashReportsFolder::Unsupported
            : CrashReportStore::the().show_directory().is_error() ? FFI::CrashReportsFolder::Failed
                                                                  : FFI::CrashReportsFolder::Shown;
        receive_event({ .tag = Event::CrashReportsFolder, .crash_reports_folder = { folder } });
        break;
    }
    case Tag::DiscardCrashReports:
        CrashReportOutbox::the().discard_all();
        break;
    case Tag::EstimateBrowsingDataSizes:
        application.estimate_browsing_data_size_accessed_since(since(action.estimate_browsing_data_sizes.since_milliseconds))
            ->when_resolved([weak_this = make_weak_ptr<SettingsUI>()](Application::BrowsingDataSizes const& sizes) {
                if (auto self = weak_this.strong_ref())
                    self->receive_event({ .tag = Event::EstimatedBrowsingDataSizes, .estimated_browsing_data_sizes = { sizes.cache_size_since_requested_time, sizes.total_cache_size, sizes.site_data_size_since_requested_time, sizes.total_site_data_size } });
            })
            .when_rejected([](Error const& error) {
                dbgln("Failed to estimate browsing data sizes: {}", error);
            });
        break;
    case Tag::ClearBrowsingData: {
        using Delete = Application::ClearBrowsingDataOptions::Delete;
        auto const& options = action.clear_browsing_data;
        application.clear_browsing_data({
                                            .since = since(options.since_milliseconds),
                                            .delete_cached_files = options.cached_files ? Delete::Yes : Delete::No,
                                            .delete_history = options.history ? Delete::Yes : Delete::No,
                                            .delete_download_history = options.download_history ? Delete::Yes : Delete::No,
                                            .delete_site_data = options.site_data ? Delete::Yes : Delete::No,
                                        })
            ->when_resolved([weak_this = make_weak_ptr<SettingsUI>()](Empty) {
                if (auto self = weak_this.strong_ref())
                    self->receive_event({ Event::ClearedBrowsingData, {} });
            })
            .when_rejected([](Error const& error) {
                dbgln("Failed to clear browser data: {}", error);
            });
        break;
    }
    case Tag::DetectDnsServer: {
        auto const& request = action.detect_dns_server;
        detect_dns_server(string_view(request.server), request.port, string_view(request.asked));
        break;
    }
    case Tag::LoadPasskeys:
        load_passkeys();
        break;
    case Tag::RemovePasskey:
        remove_passkey(MUST(String::from_utf8(string_view(action.remove_passkey._0))));
        break;
    }
}

// Finds the preferred way to ask the DNS server, where a port of 0 means the default one.
void SettingsUI::detect_dns_server(ByteString server, u16 port, ByteString asked)
{
    auto report = [weak_this = make_weak_ptr<SettingsUI>(), asked = move(asked)](ByteString const& url) {
        if (auto self = weak_this.strong_ref())
            self->receive_event({ .tag = Event::DetectedDnsServer, .detected_dns_server = { .asked = ffi_bytes(asked), .url = ffi_bytes(url) } });
    };
    auto report_failure = [report](Error const& error) {
        dbgln("Failed to detect the DNS server: {}", error);
        report({});
    };

    auto instance = Application::request_server_manager().browser_instance(Application::default_session());
    if (instance.is_error())
        return report_failure(instance.error());
    instance.value()->control_client().detect_dns_server(move(server), port)->when_resolved(move(report)).when_rejected(move(report_failure));
}

void SettingsUI::load_passkeys()
{
    // NB: The user opened the settings to see the passkeys, so the platform can ask them to open what keeps them.
    Passkeys::open_storage([weak_this = make_weak_ptr<SettingsUI>()] {
        if (auto self = weak_this.strong_ref())
            self->send_passkeys();
    });
}

void SettingsUI::platform_passkeys_did_change()
{
    if (m_shows_passkeys)
        send_passkeys();
}

void SettingsUI::send_passkeys()
{
    // NB: A first read of the passkeys tells the pages that show them that they changed. This page gets them below.
    m_shows_passkeys = false;
    auto data = Passkeys::passkeys_for_settings();
    m_shows_passkeys = true;
    async_send_message("loadPasskeys"sv, move(data));
}

void SettingsUI::remove_passkey(JsonValue const& id)
{
    if (!id.is_string())
        return;
    // NB: The user asked to remove the passkey, so the platform can ask them to open what keeps it. The platform
    //     removes nothing while that is not open.
    Passkeys::open_storage([weak_this = make_weak_ptr<SettingsUI>(), id = id.as_string()] {
        auto self = weak_this.strong_ref();
        if (!self)
            return;
        // NB: A removal that passes sends the passkeys to each page that shows them, and this is one.
        if (!Passkeys::remove_passkey(id)) {
            self->async_send_message("passkeyRemovalFailed"sv, JsonValue {});
            self->send_passkeys();
        }
    });
}

}
