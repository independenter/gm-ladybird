/*
 * Copyright (c) 2026-present, the Ladybird developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

// The SKF (GM/T 0016) section of about:settings. The configuration lives in
// ~/.config/Ladybird/skf.conf, which the settings process reads and writes through the
// "getSkfConfig"/"setSkfConfig" interfaces; "probeSkfLibrary" runs the GM/T 0016 health check.

const libraryList = document.querySelector("#skf-library-list");
const newLibrary = document.querySelector("#skf-new-library");
const addButton = document.querySelector("#skf-add-library");
const T = text => (window.ladybirdT ? window.ladybirdT(text) : text);
const pinField = document.querySelector("#skf-pin");
const savePin = document.querySelector("#skf-save-pin");
const caFileField = document.querySelector("#skf-ca-file");
const status = document.querySelector("#skf-status");

let libraries = [];

function render() {
    libraryList.replaceChildren();
    for (const library of libraries) {
        const row = document.createElement("div");
        row.className = "card-group inline-container control-row";

        const name = document.createElement("span");
        name.textContent = library;
        name.style.fontFamily = "monospace";
        name.style.overflowWrap = "anywhere";
        row.appendChild(name);

        const health = document.createElement("span");
        health.className = "description";
        health.textContent = "…";
        health.dataset.library = library;
        row.appendChild(health);

        const check = document.createElement("button");
        check.className = "secondary-button";
        check.textContent = T("Health check");
        check.addEventListener("click", () => {
            health.textContent = "…";
            ladybird.sendMessage("probeSkfLibrary", { library });
        });
        row.appendChild(check);

        const remove = document.createElement("button");
        remove.className = "secondary-button";
        remove.textContent = T("Remove");
        remove.addEventListener("click", () => {
            libraries = libraries.filter(entry => entry !== library);
            render();
            save();
        });
        row.appendChild(remove);

        libraryList.appendChild(row);
    }
}

function save() {
    ladybird.sendMessage("setSkfConfig", {
        libraries,
        pin: pinField.value,
        savePin: savePin.checked,
        caFile: caFileField.value,
    });
    say("");
}

function say(text) {
    status.textContent = text;
}

addButton.addEventListener("click", () => {
    const path = newLibrary.value.trim();
    if (!path || libraries.includes(path))
        return;
    libraries.push(path);
    newLibrary.value = "";
    render();
    save();
});

pinField.addEventListener("change", () => save());
savePin.addEventListener("change", () => save());
caFileField.addEventListener("change", () => save());

document.addEventListener("WebUIMessage", event => {
    const { name, data } = event.detail ?? {};
    if (name === "skfConfig") {
        libraries = data.libraries ?? [];
        render();
        // The saved PIN never travels back to the page; an empty field means either none or hidden.
        pinField.value = data.pin ?? "";
        savePin.checked = data.pinSaved ?? false;
        caFileField.value = data.caFile ?? "";
    } else if (name === "skfProbeResult") {
        for (const health of libraryList.querySelectorAll("[data-library]")) {
            if (health.dataset.library === data.library)
                health.textContent = data.healthy ? "OK" : data.error;
        }
    } else if (name === "skfConfigSaved") {
        say(data.error ? T("Not saved: ") + data.error : T("Saved. New connections pick this up from the next RequestServer on."));
    }
});

document.addEventListener("WebUILoaded", () => {
    ladybird.sendMessage("getSkfConfig", {});
});
