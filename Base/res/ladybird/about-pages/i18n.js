/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

// Minimal runtime i18n for the built-in WebUI pages. The HTML keeps its English copy as the
// source of truth; when the UI language is Chinese this script swaps the strings it knows.
// The language follows LADYBIRD_UI_LANG via the WebUI bridge when the page provides one,
// otherwise the browser's navigator.language. A MutationObserver covers text that page
// scripts add later.

(function () {
    "use strict";

    const ZH = {
    "SKF/Ukey client certificates": "SKF/Ukey 客户端证书",
    "Libraries that implement GM/T 0016 and provide the client certificate for mutual TLS. The first library whose device answers the health check serves the certificates; the application and the container are the library's own.": "实现 GM/T 0016、为双向认证提供客户端证书的库。设备能通过健康检查的第一个库会被使用；应用名与容器名由库自己决定。",
    "Path of a SKF library (*.so)": "SKF 库路径 (*.so)",
    "Save the PIN on this machine": "在本机保存 PIN",
    "Issuing CA certificate (PEM, optional)": "签发 CA 证书 (PEM，可选)",
    "Health check": "健康检查",
    "Saved. New connections pick this up from the next RequestServer on.": "已保存。之后的 RequestServer 会使用新配置。",
    "Not saved: ": "保存失败：",
    "Welcome to Ladybird": "欢迎使用 Ladybird",
    "You can change any of this later in Settings.": "这些以后都可以在设置里更改。",
    "Add": "添加",
    "Add Adblock-compatible rules, one per line.": "每行一条，添加兼容 Adblock 的规则。",
    "Add filter list…": "添加过滤列表…",
    "Add engine": "添加&nbsp;引擎",
    "Add site": "添加&nbsp;站点",
    "Advanced": "高级",
    "After 1 hour": "1 小时后",
    "After 2 hours": "2 小时后",
    "After 30 minutes": "30 分钟后",
    "After 4 hours": "4 小时后",
    "After 8 hours": "8 小时后",
    "All time": "全部时间",
    "Allow audio and video": "允许音频和视频",
    "Always": "总是",
    "Always show scrollbars": "总是显示滚动条",
    "Appearance": "外观",
    "Auto": "自动",
    "Automatic connections": "自动连接",
    "Automatic service connections are paused. Individual service choices are preserved.": "后台服务的自动连接已暂停。各服务的手动选择保持不变。",
    "Block ads, trackers and more": "拦截广告、跟踪器等",
    "Block audio": "拦截音频",
    "Block audio and video": "拦截音频和视频",
    "Browsing": "浏览",
    "Browsing data": "浏览数据",
    "Choose languages for websites in order of preference": "按优先级选择网站使用的语言",
    "Clear browsing data": "清除浏览数据",
    "Clear…": "清除…",
    "Content blocking": "内容拦截",
    "Crash reports": "崩溃报告",
    "Custom DNS server": "自定义 DNS 服务器",
    "Custom filters": "自定义过滤器",
    "Custom search engines…": "自定义搜索引擎…",
    "DNS": "DNS",
    "DNS provider": "DNS 服务商",
    "DNS server": "DNS 服务器",
    "Dark": "深色",
    "Darken web pages that don’t provide a dark theme of their own.": "对未提供深色主题的网页进行加深处理。",
    "Default page zoom": "默认页面缩放",
    "Developer": "开发者",
    "Edit…": "编辑…",
    "Everything in the sidebar": "侧边栏中的全部内容",
    "Exceptions…": "例外…",
    "Expand vertical tabs on hover when collapsed": "折叠时悬停展开纵向标签页",
    "Feedback": "反馈",
    "Filter lists": "过滤列表",
    "Free the memory of tabs in the background. A tab reloads when you return to it. Tabs\n                                    that play sound, download, or have unsaved changes stay loaded.": "释放后台标签页占用的内存。回到该标签页时会重新加载。正在播放声音、下载或有未保存更改的标签页保持加载。",
    "HTTPS": "HTTPS",
    "Import list…": "导入列表…",
    "Ladybird couldn’t save your settings, so changes last only until you quit.": "Ladybird 无法保存你的设置，更改仅在退出前有效。",
    "Ladybird keeps the passkeys that you create with it on this device. Passkeys on a\n                                    security key are not listed here.": "Ladybird 将你创建的通行密钥保存在本设备上。保存在安全密钥上的通行密钥不会显示在这里。",
    "Ladybird tells you when a newer version is available. Shares your version and system\n                                type, without an identifier.": "有新版本时 Ladybird 会通知你。仅上报版本与系统类型，不含任何标识信息。",
    "Languages": "语言",
    "Languages that websites are asked to use, in order of preference.": "网站被请求使用的语言，按优先级排序。",
    "Large": "大",
    "Last 4 hours": "过去 4 小时",
    "Last hour": "过去 1 小时",
    "Layout": "布局",
    "Left": "左侧",
    "Let individually enabled services connect in the background.": "允许已启用的服务在后台连接。",
    "Light": "浅色",
    "Make default": "设为默认",
    "Manage custom search engines": "管理自定义搜索引擎",
    "Medium": "中",
    "Memory": "内存",
    "Minimum tab width": "标签页最小宽度",
    "Never": "从不",
    "New tab page URL": "新标签页 URL",
    "No settings match this search.": "没有匹配该搜索的设置。",
    "Nothing is kept": "不保留任何内容",
    "Only on the new tab page": "仅在新标签页",
    "Only when hovering the navigation toolbar": "仅悬停在导航工具栏时",
    "Open folder": "打开文件夹",
    "Open the folder containing saved crash reports.": "打开保存崩溃报告的文件夹。",
    "Opens new tabs faster, but uses more memory.": "加快新标签页的打开速度，但占用更多内存。",
    "Overrides…": "覆盖…",
    "Passkeys": "通行密钥",
    "Paste text from the clipboard when the middle mouse button is clicked.": "点击鼠标中键时粘贴剪贴板文本。",
    "Path": "路径",
    "Periodically download updates for enabled filter list subscriptions.": "定期下载已启用过滤列表订阅的更新。",
    "Permissions": "权限",
    "Port": "端口",
    "Privacy and security": "隐私与安全",
    "Remove": "移除",
    "Remove all sites": "移除全部站点",
    "Remove data": "移除数据",
    "Remove items that help pages load faster": "移除帮助页面更快加载的数据",
    "Remove items that may sign you out of most sites": "移除可能导致你在多数网站被登出的数据",
    "Remove records of downloaded files, but keep the files themselves": "删除下载记录，但保留文件本身",
    "Remove visited pages from history and address bar suggestions": "从历史记录与地址栏建议中移除访问过的页面",
    "Remove&nbsp;browsing&nbsp;data&nbsp;from:": "清除以下时间范围的浏览数据：",
    "Reports are kept on this computer until you review them": "崩溃报告保存在本机，直到你查看后处理",
    "Reset all": "全部重置",
    "Restore previous windows and tabs": "恢复上次的窗口和标签页",
    "Review reports": "查看报告",
    "Right": "右侧",
    "Same site": "同站",
    "Same subdomain": "同子域",
    "Save changes": "保存更改",
    "Scroll pages by pressing the middle mouse button and moving the mouse.": "按住鼠标中键移动即可滚动页面。",
    "Search": "搜索",
    "Search engine": "搜索引擎",
    "Search engine name": "搜索引擎名称",
    "Search settings": "搜索设置",
    "Select a language to add…": "选择要添加的语言…",
    "Settings": "设置",
    "Show Feedback button in toolbar": "在工具栏显示反馈按钮",
    "Show bookmarks bar": "显示书签栏",
    "Show home button": "显示主页按钮",
    "Show language-specific lists": "显示特定语言列表",
    "Show sidebar button": "显示侧边栏按钮",
    "Show system menu bar": "显示系统菜单栏",
    "Show tab search button": "显示标签页搜索按钮",
    "Show…": "显示…",
    "Sidebar position": "侧边栏位置",
    "Site exceptions": "站点例外",
    "Sites can ask to know your location.": "网站可以请求获取你的位置。",
    "Sites can ask to send you notifications.": "网站可以请求发送通知。",
    "Sites can ask to use your camera.": "网站可以请求使用摄像头。",
    "Sites can ask to use your microphone.": "网站可以请求使用麦克风。",
    "Sites can play audio and video on their own.": "允许网站自动播放音视频。",
    "Sites without an override use the default setting.": "未单独设置的站点使用默认值。",
    "Small": "小",
    "Startup": "启动",
    "Startup and browsing": "启动与浏览",
    "System": "系统",
    "System DNS": "系统 DNS",
    "TLS": "TLS",
    "Tabs": "标签页",
    "Tabs on the side": "标签页在侧边",
    "Tabs on top": "标签页在上方",
    "Tell websites not to sell or share your data.": "告知网站不要出售或共享你的数据。",
    "The colors of tabs, toolbars, menus and highlights.": "标签页、工具栏、菜单与高亮的配色。",
    "This setting is controlled via the command line": "该设置由命令行参数控制",
    "Today": "今天",
    "Turned off on": "关闭于",
    "Type": "类型",
    "UDP": "UDP",
    "Update enabled lists": "更新已启用的列表",
    "Use %s as a placeholder for the search query": "用 %s 作为搜索词占位符",
    "Use %s for the query. The response must use the OpenSearch JSON format.": "查询词用 %s 表示。响应须为 OpenSearch JSON 格式。",
    "Use custom title bar and window controls instead of the system window frame.": "使用自绘标题栏和窗口控制按钮，而非系统窗口边框。",
    "Use system DNS for": "以下域名使用系统 DNS",
    "Validate DNSSEC locally": "本地校验 DNSSEC",
    "Websites": "网站",
    "Whether websites are asked to show their light or dark design.": "请求网站展示浅色还是深色设计。",
    "Filter configuration keys": "过滤配置键",
    "Filter list URL": "过滤列表 URL",
    "Site policy": "站点策略",
    "Settings categories": "设置分类",
    "Close": "关闭",
    "Restore default": "恢复默认",
    "Example": "示例"
};

    // The baked-in value (data-ui-lang) is authoritative; the getUiLanguage bridge is the
    // fallback for pages that were served without it.
    let uiLang = document.documentElement.dataset.uiLang || null;

    function isChinese() {
        if (uiLang)
            return uiLang.toLowerCase().startsWith("zh");
        const nav = (navigator.language || "").toLowerCase();
        return nav.startsWith("zh");
    }

    function translateText(text) {
        if (!text)
            return text;
        // Text nodes carry the surrounding formatting whitespace of the HTML, and may carry the
        // entity-encoded forms verbatim, so look the string up by its trimmed form and keep the
        // whitespace that was around it.
        const key = text.trim().replace(/\u00a0/g, " ").replace(/\s+/g, " ");
        if (key && ZH[key] !== undefined)
            return ZH[key];
        return ZH[text] !== undefined ? ZH[text] : text;
    }

    function translateElement(el) {
        for (const node of el.childNodes) {
            if (node.nodeType === Node.TEXT_NODE) {
                const translated = translateText(node.nodeValue);
                if (translated !== node.nodeValue)
                    node.nodeValue = translated;
            } else if (node.nodeType === Node.ELEMENT_NODE) {
                translateElement(node);
            }
        }
        for (const attr of ["placeholder", "title", "aria-label", "data-title"]) {
            const value = el.getAttribute && el.getAttribute(attr);
            if (value) {
                const translated = translateText(value);
                if (translated !== value)
                    el.setAttribute(attr, translated);
            }
        }
    }

    function apply() {
        if (!isChinese())
            return;
        translateElement(document.body);
        document.title = translateText(document.title) || document.title;
    }

    document.addEventListener("WebUIMessage", event => {
        if (event.detail && event.detail.name === "uiLanguage") {
            uiLang = event.detail.data && event.detail.data.lang ? String(event.detail.data.lang) : null;
            apply();
        }
    });

    // Ask the browser for the UI language (navigator.language follows the system locale, not the
    // browser's own language setting). The listener above is registered first so the reply lands.
    if (window.ladybird && window.ladybird.sendMessage)
        window.ladybird.sendMessage("getUiLanguage", {});

    const observer = new MutationObserver(mutations => {
        if (!isChinese())
            return;
        for (const mutation of mutations) {
            for (const node of mutation.addedNodes) {
                if (node.nodeType === Node.ELEMENT_NODE)
                    translateElement(node);
                else if (node.nodeType === Node.TEXT_NODE && node.parentElement)
                    translateElement(node.parentElement);
            }
        }
    });

    document.addEventListener("DOMContentLoaded", () => {
        apply();
        observer.observe(document.body, { childList: true, subtree: true });
    });

    // Exposed for page scripts that build strings at runtime.
    window.ladybirdT = text => (isChinese() && ZH[text] !== undefined ? ZH[text] : text);
})();
