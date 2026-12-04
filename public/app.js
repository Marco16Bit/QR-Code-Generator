const form = document.querySelector("#qr-form");
const contentInput = document.querySelector("#content");
const expirationSelect = document.querySelector("#expiration");
const expirationHint = document.querySelector("#expiration-hint");
const charCount = document.querySelector("#char-count");
const message = document.querySelector("#form-message");
const generateButton = document.querySelector("#generate-button");
const emptyState = document.querySelector("#empty-state");
const qrResult = document.querySelector("#qr-result");
const qrImage = document.querySelector("#qr-image");
const expiryInfo = document.querySelector("#expiry-info");
const downloadLink = document.querySelector("#download-link");
const historyList = document.querySelector("#history-list");
const historyEmpty = document.querySelector("#history-empty");
const historyCount = document.querySelector("#history-count");

function updateByteCount(value) {
  charCount.textContent = `${new TextEncoder().encode(value).length} / 2048 octeți`;
}

function updateExpirationHint() {
  expirationHint.textContent = expirationSelect.value === "never"
    ? "Codul conține direct textul sau URL-ul și nu depinde de aplicație."
    : "QR-ul conține direct destinația; termenul nu oprește scanarea după expirare.";
}

contentInput.addEventListener("input", () => {
  updateByteCount(contentInput.value);
});

expirationSelect.addEventListener("change", updateExpirationHint);
updateExpirationHint();

function showQr(svg, expiresAt) {
  const imageUrl = `data:image/svg+xml;charset=utf-8,${encodeURIComponent(svg)}`;
  qrImage.src = imageUrl;
  downloadLink.href = imageUrl;
  qrResult.dataset.expiresAt = expiresAt || "";
  emptyState.hidden = true;
  qrResult.hidden = false;
  updateCountdowns();
}

function formatDate(value) {
  const date = new Date(value);
  return Number.isNaN(date.getTime())
    ? value
    : new Intl.DateTimeFormat("ro-RO", { dateStyle: "medium", timeStyle: "short" }).format(date);
}

function expirationText(value) {
  const expiration = new Date(value);
  const remaining = expiration.getTime() - Date.now();
  if (Number.isNaN(remaining)) return "Termen de expirare invalid";
  if (remaining <= 0) return `Termen depășit la ${formatDate(value)} — QR-ul rămâne scanabil`;

  const seconds = Math.ceil(remaining / 1000);
  const days = Math.floor(seconds / 86400);
  const hours = Math.floor((seconds % 86400) / 3600);
  const minutes = Math.floor((seconds % 3600) / 60);
  const rest = seconds % 60;
  return `Expiră la ${formatDate(value)} · în ${days}z ${hours}h ${minutes}m ${rest}s`;
}

function updateCountdowns() {
  if (!qrResult.hidden) {
    const expiresAt = qrResult.dataset.expiresAt;
    expiryInfo.textContent = expiresAt
      ? expirationText(expiresAt)
      : "Valabilitate: întotdeauna";
  }

  for (const label of historyList.querySelectorAll(".history-expiry[data-expires-at]")) {
    label.textContent = expirationText(label.dataset.expiresAt);
    label.classList.toggle("expired", new Date(label.dataset.expiresAt).getTime() <= Date.now());
  }
}

function renderHistory(items) {
  historyList.replaceChildren();
  historyEmpty.hidden = items.length > 0;
  historyCount.textContent = `${items.length} ${items.length === 1 ? "cod" : "coduri"}`;

  for (const item of items) {
    const entry = document.createElement("li");
    entry.className = "history-item";

    const details = document.createElement("div");
    details.className = "history-details";

    const text = document.createElement("span");
    text.className = "history-text";
    text.textContent = item.content;

    const date = document.createElement("time");
    date.className = "history-date";
    date.dateTime = item.created_at;
    date.textContent = formatDate(item.created_at);

    const expiry = document.createElement("span");
    expiry.className = "history-expiry";
    if (item.expires_at) {
      expiry.dataset.expiresAt = item.expires_at;
    } else {
      expiry.textContent = "Valabilitate: întotdeauna";
    }

    const openButton = document.createElement("button");
    openButton.className = "history-open";
    openButton.type = "button";
    openButton.textContent = "Vezi codul";
    openButton.addEventListener("click", async () => {
      openButton.disabled = true;
      try {
        const response = await fetch(`/api/qr/${encodeURIComponent(item.id)}`);
        const result = await response.json();
        if (!response.ok) throw new Error(result.error || "Codul nu a putut fi încărcat.");
        showQr(result.qr_svg, result.expires_at);
        contentInput.value = result.content;
        updateByteCount(result.content);
        message.textContent = "";
      } catch (error) {
        message.textContent = error.message;
      } finally {
        openButton.disabled = false;
      }
    });

    details.append(text, date, expiry);
    entry.append(details, openButton);
    historyList.append(entry);
  }
  updateCountdowns();
}

async function loadHistory() {
  const response = await fetch("/api/qr");
  if (!response.ok) throw new Error("Istoricul nu a putut fi încărcat.");
  renderHistory(await response.json());
}

form.addEventListener("submit", async (event) => {
  event.preventDefault();
  message.textContent = "";
  if (new TextEncoder().encode(contentInput.value).length > 2048) {
    message.textContent = "Textul trebuie să aibă cel mult 2048 de octeți.";
    return;
  }
  generateButton.disabled = true;
  generateButton.textContent = "Se generează...";

  try {
    const response = await fetch("/api/qr", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({
        content: contentInput.value,
        expiration_days: expirationSelect.value === "never" ? null : Number(expirationSelect.value),
      }),
    });
    const result = await response.json();
    if (!response.ok) throw new Error(result.error || "Codul QR nu a putut fi generat.");
    showQr(result.qr_svg, result.expires_at);
    await loadHistory();
  } catch (error) {
    message.textContent = error.message;
  } finally {
    generateButton.disabled = false;
    generateButton.innerHTML = 'Generează codul <span aria-hidden="true">→</span>';
  }
});

loadHistory().catch((error) => {
  historyEmpty.textContent = error.message;
});

setInterval(updateCountdowns, 1000);
