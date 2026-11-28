const API = "";

// Set while a large upload is running so the background status poll does not
// compete with the upload for the ESP32's single-threaded web server.
let transferInProgress = false;

// ==========================================
// HELPER: API REQUESTS
// ==========================================

async function apiPost(endpoint, params = {}) {
    const query = new URLSearchParams(params);

    const response = await fetch(
        `${API}${endpoint}?${query.toString()}`,
        { method: "POST" }
    );

    if (!response.ok) {
        throw new Error(await response.text());
    }

    return response.json();
}

// ==========================================
// CONNECTION STATUS
// ==========================================

async function updateStatus() {
    if (transferInProgress) return;

    const dot = document.getElementById("statusDot");
    const label = document.getElementById("connectionStatus");

    try {
        const response = await fetch("/api/status");

        if (!response.ok) throw new Error("Offline");

        const data = await response.json();

        dot.classList.remove("offline");
        label.textContent = "ONLINE";

        document.getElementById("brightness").value =
            data.brightness;

        document.getElementById("brightnessValue").textContent =
            Math.round(data.brightness / 255 * 100) + "%";

        document.getElementById("powerSwitch").checked =
            data.enabled;

        document.querySelectorAll(".animation-card").forEach(card => {
            card.classList.toggle(
                "active",
                card.dataset.animation === data.mode
            );
        });

        highlightActiveGif(data.mode === "gif" ? data.gif : "");

    } catch (error) {
        dot.classList.add("offline");
        label.textContent = "OFFLINE";
    }
}

// ==========================================
// ANIMATION SELECTION
// ==========================================

document.querySelectorAll(".animation-card").forEach(card => {

    card.addEventListener("click", async () => {

        const animation = card.dataset.animation;

        try {
            await apiPost("/api/animation", {
                name: animation
            });

            document.querySelectorAll(".animation-card")
                .forEach(c => c.classList.remove("active"));

            card.classList.add("active");
            highlightActiveGif("");

        } catch (error) {
            alert("Could not change animation: " + error.message);
        }
    });
});

// ==========================================
// BRIGHTNESS CONTROL
// ==========================================

const brightnessSlider =
    document.getElementById("brightness");

brightnessSlider.addEventListener("input", () => {

    const percentage = Math.round(
        brightnessSlider.value / 255 * 100
    );

    document.getElementById("brightnessValue")
        .textContent = percentage + "%";
});

let brightnessTimer;

brightnessSlider.addEventListener("change", async () => {

    clearTimeout(brightnessTimer);

    brightnessTimer = setTimeout(async () => {

        try {
            await apiPost("/api/brightness", {
                value: brightnessSlider.value
            });
        } catch (error) {
            alert("Brightness update failed");
        }

    }, 100);
});

// ==========================================
// DISPLAY POWER
// ==========================================

document.getElementById("powerSwitch")
    .addEventListener("change", async (event) => {

        try {
            await apiPost("/api/display", {
                enabled: event.target.checked
            });
        } catch (error) {
            alert("Power update failed");
        }
    });

 // ==========================================
 // IMAGE SELECTION (ANDROID CHROME FIX)
 // ==========================================

const imageInput = document.getElementById("imageInput");
const chooseImage = document.getElementById("chooseImage");
const previewContainer =
    document.getElementById("imagePreviewContainer");

const canvas = document.getElementById("imagePreview");
const ctx = canvas.getContext("2d");

let selectedImage = null;

chooseImage.addEventListener("click", () => {
    imageInput.click();
});

imageInput.addEventListener("change", () => {

    const file = imageInput.files[0];

    if (!file) return;

    console.log("File:", file.name);
    console.log("Type:", file.type);
    console.log("Size:", file.size);

    if (file.size > 5 * 1024 * 1024) {
        alert("Image must be smaller than 5 MB.");
        return;
    }

    selectedImage = null;

    const reader = new FileReader();

    reader.onload = function(event) {

        const image = new Image();

        image.onload = function() {

            ctx.fillStyle = "#000000";
            ctx.fillRect(0, 0, 64, 32);

            const scale = Math.min(
                64 / image.width,
                32 / image.height
            );

            const width = image.width * scale;
            const height = image.height * scale;

            const x = (64 - width) / 2;
            const y = (32 - height) / 2;

            ctx.drawImage(image, x, y, width, height);

            selectedImage = file;

            previewContainer.hidden = false;

            document.getElementById("uploadStatus").textContent =
                "Image ready! You can now upload it.";

        };

        image.onerror = function() {
            alert("Chrome could not decode this image. Try another JPG.");
            selectedImage = null;
        };

        image.src = event.target.result;
    };

    reader.onerror = function() {
        alert("Could not read the selected file.");
        selectedImage = null;
    };

    reader.readAsDataURL(file);
});


// ==========================================
// CONVERT CANVAS TO RGB565
// ==========================================

function convertToRGB565() {

    const imageData = ctx.getImageData(0, 0, 64, 32);

    const pixels = imageData.data;

    const output = new Uint8Array(64 * 32 * 2);

    for (let i = 0; i < 64 * 32; i++) {

        const r = pixels[i * 4];
        const g = pixels[i * 4 + 1];
        const b = pixels[i * 4 + 2];

        // Convert RGB888 to RGB565
        const color =
            ((r & 0xF8) << 8) |
            ((g & 0xFC) << 3) |
            (b >> 3);

        // Little-endian byte order
        output[i * 2] = color & 0xFF;
        output[i * 2 + 1] = (color >> 8) & 0xFF;
    }

    return output;
}

// ==========================================
// UPLOAD IMAGE TO ESP32
// ==========================================

document.getElementById("uploadImage")
    .addEventListener("click", async () => {

        if (!selectedImage) return;

        const status = document.getElementById("uploadStatus");
        const button = document.getElementById("uploadImage");

        try {

            transferInProgress = true;
            button.disabled = true;
            button.textContent = "UPLOADING...";
            status.textContent = "Preparing image...";

            const imageBytes = convertToRGB565();

            const formData = new FormData();

            const blob = new Blob(
                [imageBytes],
                { type: "application/octet-stream" }
            );

            formData.append("image", blob, "frame.rgb565");

            status.textContent = "Transferring image...";

            const response = await fetch("/api/image", {
                method: "POST",
                body: formData
            });

            const result = await response.json();

            if (!response.ok) {
                throw new Error(result.message || "Upload failed");
            }

            status.textContent = "✓ Image uploaded successfully!";

            transferInProgress = false;
            await updateStatus();

        } catch (error) {

            status.textContent = "Upload failed: " + error.message;

        } finally {

            transferInProgress = false;
            button.disabled = false;
            button.textContent = "UPLOAD TO DISPLAY";
        }
    });

// ==========================================
// GIF LIBRARY
// ==========================================

const gifList = document.getElementById("gifList");
const gifEmpty = document.getElementById("gifEmpty");
const gifCount = document.getElementById("gifCount");

let gifLimits = {
    maxBytes: 400 * 1024,
    maxFiles: 12
};

function formatBytes(bytes) {
    if (bytes < 1024) return bytes + " B";
    if (bytes < 1024 * 1024) return (bytes / 1024).toFixed(1) + " KB";
    return (bytes / (1024 * 1024)).toFixed(2) + " MB";
}

function displayGifName(fileName) {
    return fileName.replace(/\.gif$/i, "");
}

function highlightActiveGif(activeName) {
    document.querySelectorAll(".gif-item").forEach(item => {
        const isActive = activeName !== "" && item.dataset.name === activeName;
        item.classList.toggle("active", isActive);

        const meta = item.querySelector(".gif-item-meta");
        if (meta) {
            meta.textContent = isActive
                ? "NOW PLAYING · " + item.dataset.sizeLabel
                : item.dataset.sizeLabel;
        }
    });
}

function renderGifLibrary(data) {

    gifList.querySelectorAll(".gif-item").forEach(el => el.remove());

    const gifs = data.gifs || [];

    gifEmpty.hidden = gifs.length > 0;
    gifCount.textContent =
        gifs.length + (gifs.length === 1 ? " GIF" : " GIFS");

    gifs.forEach(gif => {

        const item = document.createElement("div");
        item.className = "gif-item";
        item.dataset.name = gif.name;
        item.dataset.sizeLabel = formatBytes(gif.size).toUpperCase();

        const icon = document.createElement("div");
        icon.className = "gif-item-icon";
        icon.textContent = "🎞️";

        const info = document.createElement("div");
        info.className = "gif-item-info";

        const name = document.createElement("div");
        name.className = "gif-item-name";
        name.textContent = displayGifName(gif.name);

        const meta = document.createElement("div");
        meta.className = "gif-item-meta";
        meta.textContent = item.dataset.sizeLabel;

        info.appendChild(name);
        info.appendChild(meta);

        const actions = document.createElement("div");
        actions.className = "gif-actions";

        const playButton = document.createElement("button");
        playButton.className = "small-button play";
        playButton.textContent = "PLAY";
        playButton.addEventListener("click", () => playGif(gif.name, playButton));

        const deleteButton = document.createElement("button");
        deleteButton.className = "small-button delete";
        deleteButton.textContent = "DELETE";
        deleteButton.addEventListener("click", () => deleteGif(gif.name, deleteButton));

        actions.appendChild(playButton);
        actions.appendChild(deleteButton);

        item.appendChild(icon);
        item.appendChild(info);
        item.appendChild(actions);

        gifList.appendChild(item);
    });

    // Storage usage bar
    const storage = document.getElementById("storageInfo");

    if (data.total) {
        storage.hidden = false;

        const percent = Math.min(100, Math.round(data.used / data.total * 100));

        document.getElementById("storageFill").style.width = percent + "%";
        document.getElementById("storageLabel").textContent =
            "STORAGE · " + formatBytes(data.used) + " OF " +
            formatBytes(data.total) + " USED";
    }

    if (data.maxBytes) gifLimits.maxBytes = data.maxBytes;
    if (data.maxFiles) gifLimits.maxFiles = data.maxFiles;

    highlightActiveGif(data.active || "");
}

async function loadGifLibrary() {
    try {
        const response = await fetch("/api/gifs");

        if (!response.ok) throw new Error("Library unavailable");

        renderGifLibrary(await response.json());

    } catch (error) {
        console.log("Could not load GIF library:", error);
    }
}

async function playGif(name, button) {
    try {
        button.disabled = true;

        await apiPost("/api/gif/play", { name: name });

        document.querySelectorAll(".animation-card")
            .forEach(c => c.classList.remove("active"));

        highlightActiveGif(name);

    } catch (error) {
        alert("Could not play GIF: " + error.message);
    } finally {
        button.disabled = false;
    }
}

async function deleteGif(name, button) {

    if (!confirm("Delete \"" + displayGifName(name) + "\" from the display?")) {
        return;
    }

    try {
        button.disabled = true;

        await apiPost("/api/gif/delete", { name: name });

        await loadGifLibrary();
        await updateStatus();

    } catch (error) {
        alert("Could not delete GIF: " + error.message);
        button.disabled = false;
    }
}

document.getElementById("deleteAllGifs")
    .addEventListener("click", async (event) => {

        const button = event.currentTarget;

        if (!confirm("Delete ALL saved GIFs from the display? This cannot be undone.")) {
            return;
        }

        try {
            button.disabled = true;

            await apiPost("/api/gif/clear");

            await loadGifLibrary();
            await updateStatus();

        } catch (error) {
            alert("Could not delete GIFs: " + error.message);
        } finally {
            button.disabled = false;
        }
    });

// ==========================================
// GIF SELECTION AND PREVIEW
// ==========================================

const gifInput = document.getElementById("gifInput");
const chooseGif = document.getElementById("chooseGif");
const gifPreviewContainer = document.getElementById("gifPreviewContainer");
const gifPreview = document.getElementById("gifPreview");
const gifMeta = document.getElementById("gifMeta");
const gifStatus = document.getElementById("gifUploadStatus");
const uploadGifButton = document.getElementById("uploadGif");
const gifProgress = document.getElementById("gifProgress");
const gifProgressFill = document.getElementById("gifProgressFill");

const GIF_MAX_WIDTH = 480;

let selectedGif = null;        // in-memory Blob copy of the chosen GIF
let selectedGifName = "";
let previewUrl = null;

function setGifStatus(message, isError = false) {
    gifStatus.textContent = message;
    gifStatus.classList.toggle("error", isError);
}

function safeGifName(fileName) {
    let base = fileName.replace(/\.gif$/i, "");
    base = base.replace(/[^A-Za-z0-9_-]+/g, "_").replace(/^_+|_+$/g, "");
    base = base.slice(0, 24);

    if (!base) base = "anim";

    return base + ".gif";
}

// Read the whole file into memory in one step. After this the original file
// handle is no longer needed, which avoids Android "file not readable" errors
// that appear when the file is read lazily later.
function readFileBytes(file) {
    return new Promise((resolve, reject) => {

        if (file.arrayBuffer) {
            file.arrayBuffer().then(resolve).catch(() => readWithReader());
            return;
        }

        readWithReader();

        function readWithReader() {
            const reader = new FileReader();
            reader.onload = () => resolve(reader.result);
            reader.onerror = () => reject(reader.error || new Error("Read failed"));
            reader.readAsArrayBuffer(file);
        }
    });
}

function hasGifHeader(buffer) {
    const bytes = new Uint8Array(buffer, 0, Math.min(6, buffer.byteLength));
    const header = String.fromCharCode(...bytes);
    return header === "GIF87a" || header === "GIF89a";
}

function clearGifSelection() {
    selectedGif = null;
    selectedGifName = "";
    gifPreviewContainer.hidden = true;
    gifProgress.hidden = true;
    gifPreview.removeAttribute("src");

    if (previewUrl) {
        URL.revokeObjectURL(previewUrl);
        previewUrl = null;
    }
}

function showGifPreview(blob) {

    function onLoaded() {
        if (gifPreview.naturalWidth > GIF_MAX_WIDTH) {
            clearGifSelection();
            setGifStatus(
                "GIF is " + gifPreview.naturalWidth +
                " px wide. Maximum is " + GIF_MAX_WIDTH + " px.",
                true
            );
            return;
        }

        gifMeta.textContent =
            gifPreview.naturalWidth + " × " + gifPreview.naturalHeight +
            " PX · " + formatBytes(blob.size).toUpperCase();

        gifPreviewContainer.hidden = false;
        setGifStatus("GIF ready! You can now save it to the display.");
    }

    // First try a blob URL; if the browser refuses, fall back to a data URL.
    // Both come from the in-memory copy, not the original file.
    previewUrl = URL.createObjectURL(blob);

    gifPreview.onload = onLoaded;

    gifPreview.onerror = function() {
        const reader = new FileReader();

        reader.onload = () => {
            gifPreview.onerror = () => {
                clearGifSelection();
                setGifStatus("This browser could not decode the GIF.", true);
            };
            gifPreview.src = reader.result;
        };

        reader.onerror = () => {
            clearGifSelection();
            setGifStatus("This browser could not decode the GIF.", true);
        };

        reader.readAsDataURL(blob);
    };

    gifPreview.src = previewUrl;
}

chooseGif.addEventListener("click", () => {
    gifInput.click();
});

gifInput.addEventListener("change", async () => {

    const picked = gifInput.files[0];

    if (!picked) return;

    clearGifSelection();
    setGifStatus("Reading file...");

    let buffer;

    try {
        buffer = await readFileBytes(picked);
    } catch (error) {
        setGifStatus(
            "Could not read this file (" + (error.name || "error") + "). " +
            "Try picking it from the Files or Downloads app instead of " +
            "Photos or a cloud drive, or save a copy on the phone first.",
            true
        );
        gifInput.value = "";
        return;
    }

    gifInput.value = "";   // allows picking the same file again later

    if (buffer.byteLength > gifLimits.maxBytes) {
        setGifStatus(
            "GIF is " + formatBytes(buffer.byteLength) + ". Maximum is " +
            formatBytes(gifLimits.maxBytes) + ".",
            true
        );
        return;
    }

    if (buffer.byteLength < 32 || !hasGifHeader(buffer)) {
        setGifStatus("This file is not a valid GIF.", true);
        return;
    }

    selectedGif = new Blob([buffer], { type: "image/gif" });
    selectedGifName = picked.name || "anim.gif";

    showGifPreview(selectedGif);
});

// ==========================================
// UPLOAD GIF TO ESP32
// ==========================================

// XMLHttpRequest is used instead of fetch() so upload progress is available.
function xhrUpload(url, formData, onProgress) {
    return new Promise((resolve, reject) => {

        const xhr = new XMLHttpRequest();

        xhr.open("POST", url);
        xhr.timeout = 90000;

        xhr.upload.onprogress = (event) => {
            if (event.lengthComputable) {
                onProgress(event.loaded / event.total);
            }
        };

        xhr.onload = () => {
            let body = {};

            try {
                body = JSON.parse(xhr.responseText);
            } catch (e) {}

            if (xhr.status >= 200 && xhr.status < 300) {
                resolve(body);
            } else {
                const error = new Error(body.message || ("HTTP " + xhr.status));
                error.fatal = true;   // the ESP32 answered: retrying will not help
                reject(error);
            }
        };

        xhr.onerror = () => reject(new Error("Network error"));
        xhr.ontimeout = () => reject(new Error("Timed out"));

        xhr.send(formData);
    });
}

uploadGifButton.addEventListener("click", async () => {

    if (!selectedGif) return;

    const MAX_ATTEMPTS = 3;

    try {

        transferInProgress = true;
        uploadGifButton.disabled = true;
        uploadGifButton.textContent = "UPLOADING...";
        gifProgress.hidden = false;
        gifProgressFill.style.width = "0%";

        const fileName = safeGifName(selectedGifName);

        let lastError = null;

        for (let attempt = 1; attempt <= MAX_ATTEMPTS; attempt++) {

            try {
                setGifStatus(
                    attempt === 1
                        ? "Uploading GIF..."
                        : "Connection hiccup, retrying (" + attempt + "/" + MAX_ATTEMPTS + ")..."
                );

                const formData = new FormData();
                formData.append("gif", selectedGif, fileName);

                await xhrUpload(
                    "/api/gif/upload?size=" + selectedGif.size,
                    formData,
                    (fraction) => {
                        gifProgressFill.style.width =
                            Math.round(fraction * 100) + "%";
                    }
                );

                lastError = null;
                break;

            } catch (error) {
                lastError = error;

                if (error.fatal) break;

                await new Promise(r => setTimeout(r, 1500));
            }
        }

        if (lastError) throw lastError;

        gifProgressFill.style.width = "100%";
        setGifStatus("✓ GIF saved and playing!");

        transferInProgress = false;

        await loadGifLibrary();
        await updateStatus();

        document.querySelectorAll(".animation-card")
            .forEach(c => c.classList.remove("active"));

    } catch (error) {

        setGifStatus("Upload failed: " + error.message, true);

    } finally {

        transferInProgress = false;
        uploadGifButton.disabled = false;
        uploadGifButton.textContent = "SAVE & PLAY ON DISPLAY";
    }
});

// ==========================================
// INITIALIZATION
// ==========================================

updateStatus();
loadGifLibrary();

setInterval(updateStatus, 5000);
