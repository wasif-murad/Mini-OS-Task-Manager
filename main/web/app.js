
const $ = (id) => document.getElementById(id);

const rows = $("process-rows");
const search = $("search");

let latestProcesses = [];
let currentView = "processes";
let refreshInProgress = false;

/* ---------------- CPU HISTORY GRAPH ---------------- */

const CPU_HISTORY_LIMIT = 60;

const cpuHistory = [];
const cpuCore0History = [];
const cpuCore1History = [];

function addCPUHistory(history, value) {
  if (
    value === null ||
    value === undefined ||
    value === ""
  ) {
    history.push(null);
  } else {
    const number = Number(value);

    history.push(
      Number.isFinite(number)
        ? Math.max(0, Math.min(100, number))
        : null
    );
  }

  if (history.length > CPU_HISTORY_LIMIT) {
    history.shift();
  }
}

function createCPUPoints(history) {
  const width = 600;
  const height = 190;

  return history
    .map((value, index) => {
      if (value === null) {
        return null;
      }

      const x = history.length === 1
        ? width
        : (index / (CPU_HISTORY_LIMIT - 1)) * width;

      const y = height - (value / 100) * height;

      return `${x.toFixed(2)},${y.toFixed(2)}`;
    })
    .filter(point => point !== null)
    .join(" ");
}

function updateCPUChart(
  value,
  averageValue,
  peakValue,
  core0Value,
  core1Value,
  coreCount
) {
  const cpu = Number(value);

  if (!Number.isFinite(cpu)) {
    return;
  }

  const safeCPU = Math.max(0, Math.min(100, cpu));

  /* Store overall CPU history */
  addCPUHistory(cpuHistory, safeCPU);

  /* Store Core 0 history */
  addCPUHistory(cpuCore0History, core0Value);

  /* Store Core 1 history */
  if (Number(coreCount) === 1) {
    addCPUHistory(cpuCore1History, null);
  } else {
    addCPUHistory(cpuCore1History, core1Value);
  }

  const current = cpuHistory[cpuHistory.length - 1];

  const average = Number.isFinite(Number(averageValue))
    ? Number(averageValue)
    : cpuHistory.reduce((sum, item) => sum + (item ?? 0), 0) /
      cpuHistory.filter(item => item !== null).length;

  const peak = Number.isFinite(Number(peakValue))
    ? Number(peakValue)
    : Math.max(...cpuHistory.filter(item => item !== null));

  if ($("cpu-current")) {
    $("cpu-current").textContent = formatCPU(current);
  }

  if ($("cpu-average")) {
    $("cpu-average").textContent = formatCPU(average);
  }

  if ($("cpu-peak")) {
    $("cpu-peak").textContent = formatCPU(peak);
  }

  /* ---------------- Overall CPU line ---------------- */

  const overallLine = $("cpu-line");
  const overallArea = $("cpu-area");

  const overallPoints = createCPUPoints(cpuHistory);

  if (overallLine) {
    overallLine.setAttribute("points", overallPoints);
  }

  /* ---------------- Core 0 CPU line ---------------- */

  const core0Line = $("cpu-core-0-line");

  if (core0Line) {
    core0Line.setAttribute(
      "points",
      createCPUPoints(cpuCore0History)
    );
  }

  /* ---------------- Core 1 CPU line ---------------- */

  const core1Line = $("cpu-core-1-line");

  if (core1Line) {
    core1Line.setAttribute(
      "points",
      createCPUPoints(cpuCore1History)
    );
  }

  /* ---------------- Overall CPU shaded area ---------------- */

  if (overallArea && overallPoints) {
    const height = 190;

    const firstX = cpuHistory.length === 1
      ? 600
      : 0;

    const lastX = cpuHistory.length === 1
      ? 600
      : ((cpuHistory.length - 1) /
        (CPU_HISTORY_LIMIT - 1)) * 600;

    overallArea.setAttribute(
      "d",
      `M ${firstX} ${height} L ${overallPoints.replace(/,/g, " ")} ` +
      `L ${lastX} ${height} Z`
    );
  }
}


/* ---------------- CPU CORE DISPLAY ---------------- */

function updateCPUCoreDisplay(info) {
  const coreCount = Number(info.cpu_core_count);

  const core0Element = $("cpu-core-0");
  const core1Element = $("cpu-core-1");
  const warning = $("cpu-warning");

  if (core0Element) {
    core0Element.textContent =
      formatCPU(info.cpu_core_0);
  }

  if (core1Element) {
    if (coreCount === 1) {
      core1Element.textContent = "N/A";
    } else {
      core1Element.textContent =
        formatCPU(info.cpu_core_1);
    }
  }

  /*
   * Display a warning when overall CPU usage
   * reaches 80 percent.
   */
  if (warning) {
    const overall = Number(info.cpu_usage);

    if (
      Number.isFinite(overall) &&
      overall >= 80
    ) {
      warning.textContent =
        "High CPU utilization detected: " +
        formatCPU(overall);

      warning.classList.add("show");
    } else {
      warning.classList.remove("show");
    }
  }
}


/* ---------------- Common Helpers ---------------- */

function notify(message) {
  const toast = $("toast");

  if (!toast) return;

  toast.textContent = message;
  toast.classList.add("show");

  window.setTimeout(() => {
    toast.classList.remove("show");
  }, 2300);
}

function escapeHTML(value) {
  return String(value ?? "").replace(/[&<>"']/g, char => ({
    "&": "&amp;",
    "<": "&lt;",
    ">": "&gt;",
    '"': "&quot;",
    "'": "&#39;"
  })[char]);
}

function formatBytes(bytes) {
  const value = Number(bytes) || 0;

  if (value >= 1024) {
    return (value / 1024).toFixed(1) + " KB";
  }

  return value + " B";
}

function formatUptime(seconds) {
  const value = Math.max(0, Number(seconds) || 0);

  const d = Math.floor(value / 86400);
  const h = Math.floor((value % 86400) / 3600);
  const m = Math.floor((value % 3600) / 60);

  return (d ? d + "d " : "") + h + "h " + m + "m";
}

function formatCPU(value) {
  if (
    value === null ||
    value === undefined ||
    value === ""
  ) {
    return "N/A";
  }

  const cpu = Number(value);

  if (!Number.isFinite(cpu)) {
    return "N/A";
  }

  return Math.max(0, Math.min(100, cpu)).toFixed(2) + "%";
}


/* ---------------- Navigation ---------------- */

function showView(view) {
  currentView = view;

  document.querySelectorAll(".view").forEach(el => {
    el.classList.remove("active-view");
  });

  const target = $("view-" + view);

  if (target) {
    target.classList.add("active-view");
  }

  document.querySelectorAll(".nav-item").forEach(btn => {
    btn.classList.toggle(
      "active",
      btn.dataset.view === view
    );
  });

  const pageTitle = $("page-title");

  if (pageTitle) {
    pageTitle.textContent =
      view === "files"
        ? "File Manager"
        : view === "calculator"
          ? "Calculator"
          : "Processes";
  }

  if (view === "files") {
    refreshFiles();
  }
}

document.querySelectorAll(".nav-item[data-view]").forEach(btn => {
  btn.addEventListener("click", () => {
    showView(btn.dataset.view);
  });
});


/* ---------------- Process Manager UI ---------------- */

function renderProcesses() {
  const filter = search.value.trim().toLowerCase();

  const list = latestProcesses.filter(p =>
    String(p.name || "").toLowerCase().includes(filter)
  );

  if (!list.length) {
    rows.innerHTML =
      '<tr><td colspan="7" class="empty">' +
      'No registered processes found.</td></tr>';

    return;
  }

  rows.innerHTML = list.map(p => {
    const state = String(p.status || "Unknown");
    const stateClass = state.toLowerCase();

    const safeName = escapeHTML(p.name || "Unknown");
    const safeState = escapeHTML(state);

    const cpu = formatCPU(p.cpu);

    const id = Number(p.id) || 0;

    let controls = p.protected
      ? '<span class="muted">Protected</span>'

      : state === "Suspended"

        ? '<button class="action" data-id="' + id +
        '" data-action="resume">Resume</button>' +
        '<button class="action danger" data-id="' + id +
        '" data-action="terminate">End task</button>'

        : '<button class="action" data-id="' + id +
        '" data-action="suspend">Suspend</button>' +
        '<button class="action danger" data-id="' + id +
        '" data-action="terminate">End task</button>';

    const appButton = p.name === "Calculator"

      ? '<button class="action" data-open-app="calculator">Open</button>'

      : p.name === "File Manager"

        ? '<button class="action" data-open-app="files">Open</button>'

        : '';

    return (
      '<tr>' +

      '<td><div class="process-name">' +
      '<span class="app-icon">' +
      escapeHTML(String(p.name || "?").slice(0, 1)) +
      '</span>' +
      safeName +
      '</div></td>' +

      '<td><span class="state ' +
      escapeHTML(stateClass) + '">' +
      safeState +
      '</span></td>' +

      '<td class="muted">' +
      cpu +
      '</td>' +

      '<td>' +
      formatBytes(p.memory_bytes) +
      ' <span class="muted">free stack</span>' +
      '</td>' +

      '<td>' +
      (Number(p.priority) || 0) +
      '</td>' +

      '<td class="muted">' +
      id +
      '</td>' +

      '<td>' +
      appButton +
      controls +
      '</td>' +

      '</tr>'
    );
  }).join("");
}


/* ---------------- Refresh Process Information ---------------- */

async function refreshProcesses() {
  if (refreshInProgress) {
    return;
  }

  refreshInProgress = true;

  try {
    const [procRes, infoRes] = await Promise.all([
      fetch("/api/processes", {
        cache: "no-store"
      }),

      fetch("/api/system/info", {
        cache: "no-store"
      })
    ]);

    if (!procRes.ok || !infoRes.ok) {
      throw new Error("API request failed");
    }

    const procData = await procRes.json();
    const info = await infoRes.json();

    latestProcesses = Array.isArray(procData.processes)
      ? procData.processes
      : [];

    $("process-count").textContent =
      Number(info.registered_processes) || 0;

    $("free-heap").textContent =
      formatBytes(info.free_heap);

    $("uptime").textContent =
      formatUptime(info.uptime_seconds);

    /* Overall CPU usage */
    $("cpu-usage").textContent =
      formatCPU(info.cpu_usage);

    /* Core 0 and Core 1 CPU usage */
    updateCPUCoreDisplay(info);

    /* Update all three CPU history lines */
    updateCPUChart(
      info.cpu_usage,
      info.cpu_average,
      info.cpu_peak,
      info.cpu_core_0,
      info.cpu_core_1,
      info.cpu_core_count
    );

    $("last-updated").textContent =
      "Last updated: " + new Date().toLocaleTimeString();

    renderProcesses();

  } catch (err) {
    console.error("Process refresh failed:", err);

    rows.innerHTML =
      '<tr><td colspan="7" class="empty">' +
      'Cannot reach ESP32. Check Wi-Fi and refresh.' +
      '</td></tr>';

    $("last-updated").textContent =
      "Device unavailable";

  } finally {
    refreshInProgress = false;
  }
}


/* ---------------- Process Controls ---------------- */

rows.addEventListener("click", async event => {
  const openButton = event.target.closest(
    "button[data-open-app]"
  );

  if (openButton) {
    showView(openButton.dataset.openApp);
    return;
  }

  const button = event.target.closest(
    "button[data-action]"
  );

  if (!button) {
    return;
  }

  const id = Number(button.dataset.id);
  const action = button.dataset.action;

  if (
    action === "terminate" &&
    !confirm("Request this application to stop?")
  ) {
    return;
  }

  button.disabled = true;

  try {
    const response = await fetch(
      "/api/process/control",
      {
        method: "POST",

        headers: {
          "Content-Type": "application/json"
        },

        body: JSON.stringify({
          id,
          action
        })
      }
    );

    const result = await response.json();

    if (!response.ok || !result.ok) {
      throw new Error(
        result.message || "Operation rejected"
      );
    }

    notify(action + " requested");

    window.setTimeout(refreshProcesses, 300);

  } catch (err) {
    notify("Action failed: " + err.message);

  } finally {
    button.disabled = false;
  }
});

search.addEventListener("input", renderProcesses);

$("refresh").addEventListener(
  "click",
  refreshProcesses
);


/* ---------------- Calculator ---------------- */

let calcValue = "0";
let calcStored = null;
let calcOperator = null;
let calcWaiting = false;
let calcExpression = "";

function updateCalc() {
  $("calc-display").textContent = calcValue;

  $("calc-expression").textContent =
    calcExpression;
}

function calcNumber(n) {
  if (
    calcWaiting ||
    calcValue === "Error"
  ) {
    calcValue = n;
    calcWaiting = false;

  } else if (calcValue === "0") {
    calcValue = n;

  } else if (
    calcValue.replace(/[^0-9]/g, "").length < 14
  ) {
    calcValue += n;
  }

  updateCalc();
}

function calcDecimal() {
  if (
    calcWaiting ||
    calcValue === "Error"
  ) {
    calcValue = "0.";
    calcWaiting = false;

  } else if (!calcValue.includes(".")) {
    calcValue += ".";
  }

  updateCalc();
}

function calculate(a, b, op) {
  if (op === "add") {
    return a + b;
  }

  if (op === "subtract") {
    return a - b;
  }

  if (op === "multiply") {
    return a * b;
  }

  if (op === "divide") {
    return b === 0 ? NaN : a / b;
  }

  return b;
}

function cleanNumber(n) {
  if (!Number.isFinite(n)) {
    return "Error";
  }

  const rounded =
    Number.parseFloat(n.toPrecision(12));

  return String(rounded);
}

function calcChooseOperator(op) {
  const input = Number(calcValue);

  if (!Number.isFinite(input)) {
    return;
  }

  if (
    calcOperator &&
    !calcWaiting &&
    calcStored !== null
  ) {
    const result = calculate(
      calcStored,
      input,
      calcOperator
    );

    calcValue = cleanNumber(result);

    calcStored = Number(calcValue);

  } else {
    calcStored = input;
  }

  calcOperator = op;
  calcWaiting = true;

  calcExpression =
    calcValue + " " +
    ({
      add: "+",
      subtract: "−",
      multiply: "×",
      divide: "÷"
    }[op]);

  updateCalc();
}

function calcEquals() {
  if (
    !calcOperator ||
    calcStored === null ||
    calcWaiting
  ) {
    return;
  }

  const second = Number(calcValue);
  const op = calcOperator;

  const result = calculate(
    calcStored,
    second,
    op
  );

  calcExpression =
    calcStored + " " +
    ({
      add: "+",
      subtract: "−",
      multiply: "×",
      divide: "÷"
    }[op]) +
    " " + second + " =";

  calcValue = cleanNumber(result);

  calcStored = null;
  calcOperator = null;
  calcWaiting = true;

  updateCalc();
}

function calculatorAction(key) {
  if (key === "clear") {
    calcValue = "0";
    calcStored = null;
    calcOperator = null;
    calcWaiting = false;
    calcExpression = "";

  } else if (key === "backspace") {
    if (!calcWaiting) {
      calcValue =
        calcValue.length > 1
          ? calcValue.slice(0, -1)
          : "0";
    }

  } else if (key === "decimal") {
    calcDecimal();
    return;

  } else if (key === "sign") {
    if (
      calcValue !== "0" &&
      calcValue !== "Error"
    ) {
      calcValue = calcValue.startsWith("-")
        ? calcValue.slice(1)
        : "-" + calcValue;
    }

  } else if (key === "percent") {
    const n = Number(calcValue);

    if (Number.isFinite(n)) {
      calcValue = cleanNumber(n / 100);
    }

  } else if (key === "equals") {
    calcEquals();

  } else if (
    ["add", "subtract", "multiply", "divide"].includes(key)
  ) {
    calcChooseOperator(key);
    return;
  }

  updateCalc();
}

$("view-calculator").addEventListener(
  "click",
  event => {
    const btn = event.target.closest(
      "button[data-number],button[data-key]"
    );

    if (!btn) {
      return;
    }

    if (btn.dataset.number !== undefined) {
      calcNumber(btn.dataset.number);
    } else {
      calculatorAction(btn.dataset.key);
    }
  }
);


/* ---------------- Calculator Keyboard Support ---------------- */

document.addEventListener("keydown", event => {
  if (
    currentView !== "calculator" ||
    event.target.tagName === "INPUT" ||
    event.target.tagName === "TEXTAREA"
  ) {
    return;
  }

  if (/^[0-9]$/.test(event.key)) {
    calcNumber(event.key);

  } else if (event.key === ".") {
    calculatorAction("decimal");

  } else if (
    event.key === "Enter" ||
    event.key === "="
  ) {
    calculatorAction("equals");

  } else if (event.key === "Backspace") {
    calculatorAction("backspace");

  } else if (event.key === "Escape") {
    calculatorAction("clear");

  } else if (event.key === "+") {
    calculatorAction("add");

  } else if (event.key === "-") {
    calculatorAction("subtract");

  } else if (event.key === "*") {
    calculatorAction("multiply");

  } else if (event.key === "/") {
    event.preventDefault();
    calculatorAction("divide");
  }
});


/* ---------------- SPIFFS File Manager ---------------- */

let selectedFile = null;

function validFilename(name) {
  return (
    /^[A-Za-z0-9_.-]{1,31}$/.test(name) &&
    name !== "." &&
    name !== ".."
  );
}

function updateEditorSize() {
  $("editor-size").textContent =
    $("file-content").value.length +
    " characters";
}


/* ---------------- Refresh File List ---------------- */

async function refreshFiles() {
  try {
    const response = await fetch(
      "/api/files",
      {
        cache: "no-store"
      }
    );

    if (!response.ok) {
      throw new Error("Could not list files");
    }

    const data = await response.json();

    const files = Array.isArray(data.files)
      ? data.files
      : [];

    $("file-count").textContent =
      files.length +
      (files.length === 1 ? " file" : " files");

    const list = $("file-list");

    list.replaceChildren();

    if (!files.length) {
      const empty = document.createElement("div");

      empty.className = "file-empty";

      empty.textContent =
        "No files yet. Create your first file above.";

      list.appendChild(empty);

      return;
    }

    files.sort((a, b) =>
      a.name.localeCompare(b.name)
    );

    files.forEach(file => {
      const button = document.createElement("button");

      button.className =
        "file-item" +
        (file.name === selectedFile ? " selected" : "");

      const name = document.createElement("span");

      name.textContent = "▤  " + file.name;

      const size = document.createElement("small");

      size.textContent = formatBytes(file.size);

      button.append(name, size);

      button.addEventListener("click", () => {
        openFile(file.name);
      });

      list.appendChild(button);
    });

  } catch (err) {
    $("file-list").textContent =
      "File storage unavailable. Check the ESP32 serial monitor.";

    notify(err.message);
  }
}


/* ---------------- Open File ---------------- */

async function openFile(name) {
  try {
    const response = await fetch(
      "/api/files/read?name=" +
      encodeURIComponent(name),
      {
        cache: "no-store"
      }
    );

    if (!response.ok) {
      throw new Error("Could not open " + name);
    }

    $("file-content").value =
      await response.text();

    selectedFile = name;

    $("editor-title").textContent = name;

    $("editor-status").textContent =
      "File opened from ESP32 flash";

    $("file-content").disabled = false;

    $("save-file").disabled = false;

    $("delete-file").disabled = false;

    updateEditorSize();

    await refreshFiles();

  } catch (err) {
    notify(err.message);
  }
}


/* ---------------- Create File ---------------- */

async function createFile() {
  const name = $("new-file-name").value.trim();

  if (!validFilename(name)) {
    notify(
      "Use 1–31 letters, numbers, dot, dash or underscore"
    );

    return;
  }

  try {
    const response = await fetch(
      "/api/files/write?name=" +
      encodeURIComponent(name),
      {
        method: "POST",

        headers: {
          "Content-Type": "text/plain"
        },

        body: ""
      }
    );

    if (!response.ok) {
      throw new Error("Could not create file");
    }

    const result = await response.json();

    if (!result.ok) {
      throw new Error(result.message || "Create failed");
    }

    $("new-file-name").value = "";

    notify("Created " + name);

    await openFile(name);

  } catch (err) {
    notify(err.message);
  }
}


/* ---------------- Save File ---------------- */

async function saveFile() {
  if (!selectedFile) {
    return;
  }

  const content = $("file-content").value;

  if (
    new TextEncoder().encode(content).length > 8192
  ) {
    notify("File is larger than 8 KB");
    return;
  }

  try {
    const response = await fetch(
      "/api/files/write?name=" +
      encodeURIComponent(selectedFile),
      {
        method: "POST",

        headers: {
          "Content-Type": "text/plain; charset=utf-8"
        },

        body: content
      }
    );

    const result = await response.json();

    if (!response.ok || !result.ok) {
      throw new Error(
        result.message || "Save failed"
      );
    }

    $("editor-status").textContent =
      "Saved to ESP32 flash just now";

    notify("Saved " + selectedFile);

    await refreshFiles();

  } catch (err) {
    notify(err.message);
  }
}


/* ---------------- Delete File ---------------- */

async function deleteFile() {
  if (
    !selectedFile ||
    !confirm("Delete " + selectedFile + " permanently?")
  ) {
    return;
  }

  try {
    const response = await fetch(
      "/api/files/delete?name=" +
      encodeURIComponent(selectedFile),
      {
        method: "POST"
      }
    );

    const result = await response.json();

    if (!response.ok || !result.ok) {
      throw new Error(
        result.message || "Delete failed"
      );
    }

    selectedFile = null;

    $("file-content").value = "";

    $("file-content").disabled = true;

    $("save-file").disabled = true;

    $("delete-file").disabled = true;

    $("editor-title").textContent =
      "No file selected";

    $("editor-status").textContent =
      "Create or select a file to begin";

    updateEditorSize();

    notify("File deleted");

    await refreshFiles();

  } catch (err) {
    notify(err.message);
  }
}


/* ---------------- File Manager Events ---------------- */

$("create-file").addEventListener(
  "click",
  createFile
);

$("new-file-name").addEventListener(
  "keydown",
  event => {
    if (event.key === "Enter") {
      createFile();
    }
  }
);

$("save-file").addEventListener(
  "click",
  saveFile
);

$("delete-file").addEventListener(
  "click",
  deleteFile
);

$("refresh-files").addEventListener(
  "click",
  refreshFiles
);

$("file-content").addEventListener(
  "input",
  updateEditorSize
);


/* ---------------- Initial Load ---------------- */

updateCalc();

refreshProcesses();

window.setInterval(
  refreshProcesses,
  1000
);
