const form = document.querySelector("#qr-form");
const contentInput = document.querySelector("#content");
const charCount = document.querySelector("#char-count");
const message = document.querySelector("#form-message");
const generateButton = document.querySelector("#generate-button");
const emptyState = document.querySelector("#empty-state");
const qrResult = document.querySelector("#qr-result");
const qrImage = document.querySelector("#qr-image");
const downloadLink = document.querySelector("#download-link");
const historyList = document.querySelector("#history-list");
const historyEmpty = document.querySelector("#history-empty");
const historyCount = document.querySelector("#history-count");

function updateByteCount(value) {
  charCount.textContent = `${new TextEncoder().encode(value).length} / 2048 octeți`;
}

contentInput.addEventListener("input", () => {
  updateByteCount(contentInput.value);
});

function showQr(svg) {
  const imageUrl = `data:image/svg+xml;charset=utf-8,${encodeURIComponent(svg)}`;
  qrImage.src = imageUrl;
  downloadLink.href = imageUrl;
  emptyState.hidden = true;
  qrResult.hidden = false;
}

function formatDate(value) {
  const date = new Date(value);
  return Number.isNaN(date.getTime())
    ? value
    : new Intl.DateTimeFormat("ro-RO", { dateStyle: "medium", timeStyle: "short" }).format(date);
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
        showQr(result.qr_svg);
        contentInput.value = result.content;
        updateByteCount(result.content);
        message.textContent = "";
      } catch (error) {
        message.textContent = error.message;
      } finally {
        openButton.disabled = false;
      }
    });

    details.append(text, date);
    entry.append(details, openButton);
    historyList.append(entry);
  }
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
      body: JSON.stringify({ content: contentInput.value }),
    });
    const result = await response.json();
    if (!response.ok) throw new Error(result.error || "Codul QR nu a putut fi generat.");
    showQr(result.qr_svg);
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
