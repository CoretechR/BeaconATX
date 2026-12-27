"use strict";

const cards = [...document.querySelectorAll(".card")];
const saveButton = document.querySelector("#save");
const resetButton = document.querySelector("#reset");
const bootselButton = document.querySelector("#bootsel");
const notice = document.querySelector("#notice");
const storageWarning = document.querySelector("#storage-warning");
const connection = document.querySelector("#connection");
const connectionText = document.querySelector("#connection-text");
const powerState = document.querySelector("#power-state");
const inputDot = document.querySelector("#input-dot");
const inputLabel = document.querySelector("#input-label");
const saveStatus = document.querySelector("#save-status");

let saved = null;
let draft = [[0, 100, 1], [0, 100, 1]];
let connected = false;
let previewMode = -1;
let pending = 0;
let generation = 0;
let pollInFlight = false;
let rebooting = false;
let storageNeedsRepair = false;
let previewTimer;
let queue = Promise.resolve();

const REQUEST_TIMEOUT_MS = 2500;

function copySettings(settings) {
    return settings.map(mode => mode.slice());
}

function sameSettings(a, b) {
    return JSON.stringify(a) === JSON.stringify(b);
}

function message(text, error = false) {
    notice.textContent = text;
    notice.classList.toggle("error", error);
    notice.hidden = !text;
}

function candlePoint(index) {
    let value = (index ^ 0x68bc21eb) >>> 0;
    value = Math.imul(value ^ (value >>> 16), 0x7feb352d) >>> 0;
    value = Math.imul(value ^ (value >>> 15), 0x846ca68b) >>> 0;
    value = (value ^ (value >>> 16)) >>> 0;
    return (value & 0xffff) / 65535;
}

function waveform(card, mode, values) {
    const [pattern, brightness, solidOn] = values;
    const percent = brightness / 100;
    let caption = "";
    let path = "";
    let previous = 0;
    const points = 200;
    for (let i = 0; i <= points; i++) {
        const x = i * 400 / points;
        const phase = i / points;
        let level;
        if (pattern === 0) {
            level = mode === 0 || phase < .5 ? 1 : 0;
            caption = mode === 0 ? "Input on (example)" : "1 Hz input (example)";
        } else if (pattern === 1) {
            level = solidOn;
            caption = solidOn ? "Solid on" : "Solid off";
        } else if (pattern === 2) {
            const smooth = .5 - .5 * Math.cos(2 * Math.PI * phase);
            level = smooth * smooth;
            caption = "5 second cycle";
        } else if (pattern === 3) {
            level = phase < .5 ? 2 * phase : 2 * (1 - phase);
            caption = "2 second cycle";
        } else if (pattern === 4) {
            const time = (phase * 3000) % 3000;
            if (time < 300) {
                level = .5 - .5 * Math.cos(2 * Math.PI * time / 300);
            } else if (time >= 400 && time < 660) {
                level = .65 * (.5 - .5 * Math.cos(2 * Math.PI * (time - 400) / 260));
            } else {
                level = 0;
            }
            caption = "3 second cycle";
        } else if (pattern === 5) {
            const time = phase * 3000;
            const index = Math.floor(time / 120);
            const fraction = (time % 120) / 120;
            const blend = fraction * fraction * (3 - 2 * fraction);
            const first = candlePoint(index);
            level = .15 + .8 * (first + (candlePoint(index + 1) - first) * blend);
            caption = "Flicker (3 second example)";
        } else {
            const time = (phase * 3000) % 3000;
            level = time < 100 ? time / 100 : time < 200 ? 1 :
                (Math.exp(-4 * (time - 200) / 2800) - Math.exp(-4)) / (1 - Math.exp(-4));
            caption = "3 second cycle";
        }
        const y = 96 - 80 * level * percent;
        if (i === 0) {
            path = `M ${x} ${y}`;
        } else if (pattern === 0 && mode === 1 && level !== previous) {
            path += ` L ${x} ${96 - 80 * previous * percent} L ${x} ${y}`;
        } else {
            path += ` L ${x} ${y}`;
        }
        previous = level;
    }
    card.querySelector(".wave-line").setAttribute("d", path);
    card.querySelector(".wave-fill").setAttribute("d", `${path} L 400 112 L 0 112 Z`);
    card.querySelector(".wave-caption").textContent = caption;
}

function render() {
    connection.classList.toggle("online", connected);
    connectionText.textContent = rebooting ? "Rebooting" : connected ? "Connected" : "Disconnected";
    cards.forEach((card, index) => {
        const [pattern, brightness, solidOn] = draft[index];
        const patternInput = card.querySelector(".pattern");
        const brightnessInput = card.querySelector(".brightness");
        const solidInput = card.querySelector(".solid");
        patternInput.value = String(pattern);
        brightnessInput.value = String(brightness);
        solidInput.value = String(solidOn);
        card.querySelector(".solid-control").hidden = pattern !== 1;
        card.querySelector(".brightness-value").textContent = `${brightness}%`;
        [patternInput, brightnessInput, solidInput].forEach(input => {
            input.disabled = !connected || pending > 0;
        });
        const button = card.querySelector(".preview-button");
        const playing = previewMode === index;
        button.disabled = !connected || pending > 0;
        button.classList.toggle("playing", playing);
        button.querySelector("span").textContent = playing ? "Pause" : "Preview";
        button.setAttribute("aria-label", `${playing ? "Stop" : "Preview"} ${index === 0 ? "power on" : "standby"} pattern`);
        waveform(card, index, draft[index]);
    });
    const dirty = saved !== null && !sameSettings(saved, draft);
    saveStatus.textContent = saved === null ? "Connecting to device" : dirty ? "Unsaved changes" :
        storageNeedsRepair ? "Storage needs repair" : "All changes saved";
    saveButton.disabled = !connected || (!dirty && !storageNeedsRepair) || pending > 0;
    resetButton.disabled = !connected || pending > 0;
    bootselButton.disabled = !connected || pending > 0;
}

async function decode(response) {
    const data = await response.json();
    if (!response.ok) throw new Error(data.error || `Request failed (${response.status})`);
    return data;
}

async function request(path, options = {}) {
    const controller = new AbortController();
    const timeout = setTimeout(() => controller.abort(), REQUEST_TIMEOUT_MS);
    try {
        return await decode(await fetch(path, {...options, signal: controller.signal}));
    } catch (error) {
        if (error.name === "AbortError") throw new Error("Device did not respond");
        throw error;
    } finally {
        clearTimeout(timeout);
    }
}

function command(path, body = "") {
    pending++;
    generation++;
    render();
    const result = queue.then(() => request(path, {
        method: "POST",
        headers: {"Content-Type": "application/octet-stream"},
        body,
        cache: "no-store"
    }));
    queue = result.catch(() => {});
    return result.finally(() => {
        pending--;
        render();
    });
}

async function poll() {
    if (pollInFlight || pending || rebooting) return;
    pollInFlight = true;
    const requestGeneration = generation;
    try {
        const data = await request("/api/state.json", {cache: "no-store"});
        if (requestGeneration !== generation) return;
        const latest = [data.on, data.standby];
        if (saved === null || sameSettings(saved, draft)) draft = copySettings(latest);
        saved = copySettings(latest);
        connected = true;
        previewMode = data.preview;
        storageNeedsRepair = data.storage_recovered;
        storageWarning.hidden = !storageNeedsRepair;
        powerState.textContent = {on: "On", off: "Off", standby: "Standby"}[data.state] || "Unknown";
        inputDot.classList.toggle("active", data.input === 1);
        inputLabel.textContent = data.input === 1 ? "Input active" : "Input inactive";
        render();
    } catch (error) {
        if (requestGeneration !== generation) return;
        connected = false;
        powerState.textContent = "Device unavailable";
        inputDot.classList.remove("active");
        inputLabel.textContent = "Input unavailable";
        render();
    } finally {
        pollInFlight = false;
    }
}

async function preview(index) {
    try {
        if (previewMode === index) {
            await command("/api/stop");
            previewMode = -1;
        } else {
            await command("/api/preview", [index, ...draft[index]].join(","));
            previewMode = index;
        }
        message("");
        render();
    } catch (error) {
        message(`Preview failed: ${error.message}`, true);
    }
}

function updateDraft(index) {
    const card = cards[index];
    draft[index] = [
        Number(card.querySelector(".pattern").value),
        Number(card.querySelector(".brightness").value),
        Number(card.querySelector(".solid").value)
    ];
    render();
    if (previewMode === index) {
        clearTimeout(previewTimer);
        previewTimer = setTimeout(async () => {
            if (previewMode !== index) return;
            try {
                await command("/api/preview", [index, ...draft[index]].join(","));
                message("");
            } catch (error) {
                message(`Preview update failed: ${error.message}`, true);
            }
        }, 180);
    }
}

cards.forEach((card, index) => {
    card.querySelector(".pattern").addEventListener("change", () => updateDraft(index));
    card.querySelector(".solid").addEventListener("change", () => updateDraft(index));
    card.querySelector(".brightness").addEventListener("input", () => updateDraft(index));
    card.querySelector(".preview-button").addEventListener("click", () => {
        clearTimeout(previewTimer);
        preview(index);
    });
});

saveButton.addEventListener("click", async () => {
    clearTimeout(previewTimer);
    const settings = copySettings(draft);
    try {
        await command("/api/save", settings.flat().join(","));
        saved = settings;
        message("Settings saved.");
        render();
        if (previewMode >= 0) {
            try {
                await command("/api/preview", [previewMode, ...settings[previewMode]].join(","));
            } catch (error) {
                message(`Settings saved, but preview update failed: ${error.message}`, true);
            }
        }
        await poll();
    } catch (error) {
        message(`Save failed: ${error.message}`, true);
    }
});

resetButton.addEventListener("click", async () => {
    if (!window.confirm("Restore factory settings and write them to flash? Unsaved changes will be lost.")) return;
    clearTimeout(previewTimer);
    try {
        await command("/api/reset");
        saved = [[0, 100, 1], [0, 100, 1]];
        draft = copySettings(saved);
        previewMode = -1;
        message("Factory settings restored and saved.");
        render();
        await poll();
    } catch (error) {
        message(`Factory reset failed: ${error.message}`, true);
    }
});

bootselButton.addEventListener("click", async () => {
    if (!window.confirm("Reboot into BOOTSEL mode? The configurator will disconnect.")) return;
    clearTimeout(previewTimer);
    try {
        await command("/api/bootsel");
        rebooting = true;
        connected = false;
        message("Rebooting into BOOTSEL. Reconnect after updating the firmware.");
        render();
    } catch (error) {
        message(`BOOTSEL reboot failed: ${error.message}`, true);
    }
});

render();
poll();
setInterval(poll, 400);
document.addEventListener("visibilitychange", () => {
    if (!document.hidden) poll();
});
