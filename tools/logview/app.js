"use strict";
const $ = (id) => document.getElementById(id);
const PALETTE = [
  "#80bfff",
  "#a2e8c6",
  "#dfb2ff",
  "#efcc8f",
  "#83d6e5",
  "#eda584",
  "#b5b9ff",
  "#ed9bb7",
  "#acd785",
  "#dc9fe4",
  "#88b7a7",
  "#c2c4d4",
];
const LEVELS = ["TRACE", "DEBUG", "INFO", "WARN", "ERROR"];
const recordTime = (row) =>
  Number.isSafeInteger(row.time_us)
    ? row.time_us
    : Date.parse(row.timestamp) * 1000;
let savedColors = Object.create(null);
try {
  savedColors = Object.assign(
    Object.create(null),
    JSON.parse(localStorage.getItem("trace-studio-colors") || "{}"),
  );
} catch (_) {}
const state = {
  services: new Set(),
  modules: new Set(),
  levels: new Set(),
  records: [],
  cursor: 0,
  since: null,
  clearing: false,
  meta: { services: {}, modules: {}, levels: {}, files: [] },
  live: true,
  mode: "live",
  imported: [],
  selected: null,
  busy: false,
  generation: 0,
  controller: null,
  tint: true,
};
let searchTimer, toastTimer;
function color(module) {
  if (/^#[0-9a-f]{6}$/i.test(savedColors[module] || ""))
    return savedColors[module];
  let hash = 2166136261;
  for (const byte of new TextEncoder().encode(module))
    hash = Math.imul(hash ^ byte, 16777619) >>> 0;
  return PALETTE[hash % PALETTE.length];
}
function assignColors(modules) {
  const used = new Set(Object.values(savedColors));
  let changed = false;
  for (const module of Object.keys(modules).sort()) {
    if (/^#[0-9a-f]{6}$/i.test(savedColors[module] || "")) continue;
    let chosen = PALETTE.find((value) => !used.has(value));
    if (!chosen) {
      let value = 0;
      for (const c of module)
        value = (Math.imul(value, 31) + c.charCodeAt(0)) >>> 0;
      chosen =
        "#" +
        [0, 8, 16]
          .map((shift) =>
            (140 + ((value >>> shift) % 115)).toString(16).padStart(2, "0"),
          )
          .join("");
    }
    savedColors[module] = chosen;
    used.add(chosen);
    changed = true;
  }
  if (changed)
    try {
      localStorage.setItem("trace-studio-colors", JSON.stringify(savedColors));
    } catch (_) {}
}
function text(tag, value, className) {
  const el = document.createElement(tag);
  el.textContent = value;
  if (className) el.className = className;
  return el;
}
function toast(message) {
  $("toast").textContent = message;
  $("toast").hidden = false;
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => ($("toast").hidden = true), 2400);
}
function query(cursor = 0) {
  const q = new URLSearchParams();
  for (const key of ["services", "modules", "levels"])
    for (const value of state[key]) q.append(key.slice(0, -1), value);
  if ($("search").value.trim()) q.set("q", $("search").value.trim());
  for (const key of ["caller", "request"])
    if ($(key).value.trim()) q.set(key, $(key).value.trim());
  for (const key of ["after", "before"])
    if ($(key).value) q.set(key, new Date($(key).value).toISOString());
  if (state.since) q.set("since", state.since);
  q.set("limit", $("limit").value);
  if (cursor) q.set("cursor", String(cursor));
  return q;
}
function updateConnection(ok, label) {
  $("connection").classList.toggle("off", !ok);
  $("connection").replaceChildren(
    document.createElement("i"),
    document.createTextNode(label),
  );
}
function buildFacets(id, data, selected) {
  const container = $(id);
  if (
    container.contains(document.activeElement) &&
    document.activeElement.type === "color"
  )
    return;
  const existing = new Map(
    [...container.children].map((el) => [el.dataset.name, el]),
  );
  const keys = Object.keys(data).sort();
  for (const name of keys) {
    let row = existing.get(name);
    if (!row) {
      row = document.createElement("label");
      row.className = "facet";
      row.dataset.name = name;
      const check = document.createElement("input");
      check.type = "checkbox";
      check.setAttribute("aria-label", `Filter ${id.slice(0, -1)} ${name}`);
      check.addEventListener("change", () => {
        if (check.checked) selected.add(name);
        else selected.delete(name);
        reload();
      });
      row.append(check);
      if (id === "modules") {
        const swatch = document.createElement("input");
        swatch.type = "color";
        swatch.className = "swatch";
        swatch.title = `Color for ${name}`;
        swatch.setAttribute("aria-label", `Color for ${name}`);
        swatch.addEventListener("click", (event) => event.stopPropagation());
        swatch.addEventListener("input", () => {
          savedColors[name] = swatch.value;
          try {
            localStorage.setItem(
              "trace-studio-colors",
              JSON.stringify(savedColors),
            );
          } catch (_) {}
          renderRows();
        });
        row.append(swatch);
      }
      row.append(
        text("span", name, "facet-name"),
        text("span", "", "facet-count"),
      );
      container.append(row);
    }
    row.querySelector("[type=checkbox]").checked = selected.has(name);
    row.classList.toggle("selected", selected.has(name));
    row.querySelector(".facet-count").textContent = Number(
      data[name],
    ).toLocaleString();
    const swatch = row.querySelector("[type=color]");
    if (swatch && swatch !== document.activeElement) swatch.value = color(name);
    existing.delete(name);
  }
  for (const row of existing.values()) row.remove();
  if (!keys.length && !container.children.length)
    container.append(text("p", "No sources yet", "hint"));
  else for (const hint of container.querySelectorAll("p")) hint.remove();
}
function facets() {
  const meta = state.meta;
  assignColors(meta.modules);
  buildFacets("services", meta.services, state.services);
  buildFacets("modules", meta.modules, state.modules);
  $("service-count").textContent = Object.keys(meta.services).length;
  $("module-count").textContent = Object.keys(meta.modules).length;
  $("levels").replaceChildren();
  for (const name of LEVELS) {
    const button = text("button", name, "level-toggle");
    button.dataset.level = name;
    button.classList.toggle("selected", state.levels.has(name));
    button.setAttribute("aria-pressed", state.levels.has(name));
    button.append(text("span", meta.levels[name] || 0));
    button.addEventListener("click", () => {
      if (state.levels.has(name)) state.levels.delete(name);
      else state.levels.add(name);
      reload();
    });
    $("levels").append(button);
  }
  $("total").textContent = Number(meta.total || 0).toLocaleString();
  $("matched").textContent = Number(meta.matched || 0).toLocaleString();
  $("warnings").textContent = Number(meta.levels.WARN || 0).toLocaleString();
  $("errors").textContent = Number(meta.levels.ERROR || 0).toLocaleString();
  $("active-filters").textContent =
    `${state.services.size ? state.services.size + " services" : "All services"} · ${state.modules.size ? state.modules.size + " modules" : "All modules"}`;
  $("root").textContent = meta.root || "No files";
  $("root").title = meta.root || "";
  $("file-count").textContent = `from ${(meta.files || []).length} files`;
}
function highlight(value) {
  const fragment = document.createDocumentFragment(),
    q = $("search").value.trim().toLocaleLowerCase(),
    string = String(value ?? "");
  if (!q) {
    fragment.append(document.createTextNode(string));
    return fragment;
  }
  const lower = string.toLocaleLowerCase();
  let offset = 0,
    index;
  while ((index = lower.indexOf(q, offset)) >= 0) {
    fragment.append(
      document.createTextNode(string.slice(offset, index)),
      text("mark", string.slice(index, index + q.length)),
    );
    offset = index + q.length;
  }
  fragment.append(document.createTextNode(string.slice(offset)));
  return fragment;
}
function localTime(value) {
  const date = new Date(value);
  return {
    clock:
      date.toLocaleTimeString("en-GB", { hour12: false }) +
      "." +
      String(date.getMilliseconds()).padStart(3, "0"),
    day: date.toLocaleDateString("en-GB", { day: "2-digit", month: "short" }),
  };
}
function canTrace(row) {
  return (
    row.request &&
    row.request !== "0" &&
    row.caller !== undefined &&
    row.caller !== "0"
  );
}
function followTrace(row) {
  if (!canTrace(row)) return;
  $("caller").value = row.caller;
  $("request").value = row.request;
  state.services.clear();
  state.modules.clear();
  state.levels.clear();
  $("search").value = "";
  $("advanced").hidden = false;
  $("advanced-btn").setAttribute("aria-expanded", "true");
  reload();
  toast(`Filtering caller ${row.caller} / request ${row.request}`);
}
function renderRows() {
  const wrap = $("table-wrap"),
    scroll = wrap.scrollTop,
    fragment = document.createDocumentFragment();
  for (const [index, row] of state.records.entries()) {
    const tr = document.createElement("tr");
    tr.dataset.id = row._id;
    tr.style.setProperty("--module-color", color(row.module));
    if (state.tint) tr.style.backgroundColor = color(row.module) + "35";
    tr.classList.toggle("selected", state.selected?._id === row._id);
    tr.tabIndex = 0;
    tr.setAttribute(
      "aria-label",
      `${row.level} ${row.service} ${row.module}: ${row.message}`,
    );
    tr.addEventListener("click", () => showDetail(row));
    tr.addEventListener("keydown", (e) => {
      if (e.key === "Enter") showDetail(row);
    });
    const time = localTime(row.timestamp),
      timeCell = document.createElement("td");
    timeCell.textContent = time.clock;
    timeCell.title = `${time.day} · ${row.timestamp}`;
    const level = document.createElement("td");
    level.append(text("span", row.level, "severity " + row.level));
    tr.dataset.level = row.level;
    const cell = (value) => {
      const td = text("td", value ?? "—");
      td.title = String(value ?? "");
      return td;
    };
    const number = cell(index + 1);
    const service = cell(row.service);
    const module = cell(row.module);
    const className = cell(row.class || row.component);
    const func = cell(row.function);
    const line = cell(row.line);
    line.title = `${row.file || ""}:${row.line ?? ""}`;
    const message = document.createElement("td");
    message.className = "message-cell";
    message.append(highlight(row.message.replace(/[\r\n]+/g, " ↵ ")));
    message.title = row.message;
    if (canTrace(row)) {
      const trace = text(
        "button",
        `caller ${row.caller}  /  req ${row.request}`,
        "trace-link",
      );
      trace.title = "Filter matching caller/request IDs across services";
      trace.addEventListener("click", (e) => {
        e.stopPropagation();
        followTrace(row);
      });
      message.append(trace);
    }
    tr.append(
      number,
      timeCell,
      level,
      service,
      module,
      className,
      func,
      line,
      message,
    );
    fragment.append(tr);
  }
  $("rows").replaceChildren(fragment);
  $("shown").textContent = state.records.length.toLocaleString();
  $("empty").hidden = state.records.length > 0;
  if (!state.records.length) {
    $("empty").querySelector("h3").textContent = state.meta.total
      ? "No matching entries"
      : "No entries yet";
    $("empty").querySelector("p").textContent = state.meta.total
      ? "Try fewer filters or a different search."
      : "Start Driver or a service, or open your JSONL files.";
  }
  wrap.scrollTop = $("autoscroll").checked ? wrap.scrollHeight : scroll;
}
function showDetail(row) {
  state.selected = row;
  $("inspector").hidden = false;
  $("detail-title").textContent = row.message;
  const fields = [
    ["Timestamp", row.timestamp],
    ["Level", row.level],
    ["Service", row.service],
    ["Module", row.module],
    ["Class", row.class || row.component],
    ["Function", row.function],
    ["Location", `${row.file || ""}:${row.line ?? ""}`],
    ["PID / TID", `${row.pid ?? ""} / ${row.tid ?? ""}`],
    ["Caller", row.caller],
    ["Request", row.request],
    [
      "Source → dest",
      row.source !== undefined
        ? `${row.source} → ${row.destination}`
        : undefined,
    ],
    [
      "Interface / op",
      row.service_id !== undefined
        ? `${row.service_id} / ${row.operation}`
        : undefined,
    ],
    ["Log file", row._file],
    ["Byte offset", row._offset],
  ];
  $("detail-fields").replaceChildren();
  for (const [key, value] of fields)
    if (value !== undefined) {
      const line = document.createElement("div");
      line.className = "detail-row";
      line.append(text("span", key), text("span", value));
      $("detail-fields").append(line);
    }
  $("raw").textContent = JSON.stringify(row, null, 2);
  $("trace-btn").disabled = !canTrace(row);
  for (const tr of $("rows").children)
    tr.classList.toggle("selected", tr.dataset.id === String(row._id));
}
function notice(meta) {
  const messages = [];
  if (state.mode === "live" && state.since)
    messages.push(
      "Fresh view since " +
        new Date(state.since).toLocaleTimeString() +
        ". Reload page to see retained history.",
    );
  if (meta.invalid)
    messages.push(`${meta.invalid} invalid/oversized lines skipped`);
  if (meta.tail_skipped_bytes)
    messages.push(
      `${(meta.tail_skipped_bytes / 1048576).toFixed(1)} MiB of older file prefixes outside initial tail (serve --tail-bytes 0 for full scan)`,
    );
  if (meta.evicted)
    messages.push(`${meta.evicted} older records outside the memory window`);
  if (meta.skipped_files)
    messages.push(`${meta.skipped_files} older files outside the file limit`);
  if (meta.catching_up) messages.push("Indexing file backlog…");
  if (meta.gap)
    messages.push(
      "Live cursor fell behind the retained window; refresh to inspect available entries",
    );
  $("notice").textContent = messages.join(" · ");
  $("notice").hidden = !messages.length;
}
async function load(reset = false) {
  if (state.clearing) return;
  if (state.mode === "import") {
    renderImported();
    return;
  }
  if (state.busy && !reset) return;
  if (reset) {
    state.generation++;
    state.controller?.abort();
  }
  const generation = state.generation;
  state.busy = true;
  const controller = new AbortController();
  state.controller = controller;
  try {
    const response = await fetch(
      "/api/records?" + query(reset ? 0 : state.cursor),
      { signal: controller.signal },
    );
    if (!response.ok)
      throw Error((await response.json()).error || "Cannot read logs");
    const data = await response.json();
    if (generation !== state.generation) return;
    state.meta = data;
    state.cursor = data.cursor;
    if (reset) state.records = data.records;
    else if (data.records.length) {
      const merged = new Map(state.records.map((row) => [row._id, row]));
      for (const row of data.records) merged.set(row._id, row);
      state.records = [...merged.values()]
        .sort((a, b) => recordTime(a) - recordTime(b) || a._id - b._id)
        .slice(-Number($("limit").value));
    }
    facets();
    notice(data);
    if (reset || data.records.length) renderRows();
    updateConnection(true, state.live ? "Live files" : "Connected · paused");
    $("update-time").textContent =
      "Updated " + new Date().toLocaleTimeString("en-GB", { hour12: false });
    $("footer-status").textContent =
      `${state.records.length} shown of ${data.matched} matching · ${state.live ? "following files" : "paused"}${data.catching_up ? " · indexing" : ""}`;
    if (data.has_more && state.live) setTimeout(() => load(false), 30);
  } catch (error) {
    if (error.name !== "AbortError") {
      updateConnection(false, "Disconnected");
      $("footer-status").textContent = error.message;
    }
  } finally {
    if (generation === state.generation) state.busy = false;
  }
}
function reload() {
  load(true);
}
function matches(row) {
  if (
    (state.services.size && !state.services.has(row.service)) ||
    (state.modules.size && !state.modules.has(row.module)) ||
    (state.levels.size && !state.levels.has(row.level))
  )
    return false;
  const q = $("search").value.trim().toLocaleLowerCase();
  if (q && !JSON.stringify(row).toLocaleLowerCase().includes(q)) return false;
  for (const key of ["caller", "request"])
    if ($(key).value.trim() && String(row[key] ?? "") !== $(key).value.trim())
      return false;
  const timestamp = Date.parse(row.timestamp);
  if (
    ($("after").value && timestamp < new Date($("after").value).getTime()) ||
    ($("before").value && timestamp > new Date($("before").value).getTime())
  )
    return false;
  return true;
}
function renderImported() {
  const services = Object.create(null),
    modules = Object.create(null),
    levels = Object.create(null);
  for (const r of state.imported) {
    services[r.service] = (services[r.service] || 0) + 1;
    modules[r.module] = (modules[r.module] || 0) + 1;
    levels[r.level] = (levels[r.level] || 0) + 1;
  }
  const selected = state.imported.filter(matches);
  state.records = selected.slice(-Number($("limit").value));
  state.meta = {
    ...state.meta,
    services,
    modules,
    levels,
    total: state.imported.length,
    matched: selected.length,
  };
  facets();
  notice(state.meta);
  renderRows();
  updateConnection(true, "Local files");
  $("footer-status").textContent =
    `${state.records.length} shown of ${selected.length} matching · imported files`;
}
async function importFiles(files) {
  if (!files.length) return;
  let records = [],
    invalid = 0;
  const names = [];
  let totalBytes = 0;
  for (const file of files) {
    totalBytes += file.size;
    if (totalBytes > 40 * 1024 * 1024) {
      toast("Import limit is 40 MiB. Use the file server for larger logs.");
      return;
    }
    names.push(file.name);
    const content = await file.text();
    for (const line of content.split(/\r?\n/)) {
      if (!line.trim()) continue;
      try {
        const r = JSON.parse(line);
        if (
          !LEVELS.includes(r.level) ||
          typeof r.message !== "string" ||
          typeof r.service !== "string" ||
          typeof r.module !== "string" ||
          !r.service ||
          !r.module ||
          typeof r.timestamp !== "string" ||
          !Number.isFinite(Date.parse(r.timestamp))
        )
          throw Error("invalid record");
        for (const key of [
          "class",
          "component",
          "function",
          "file",
          "tid",
          "pid",
          "line",
          "caller",
          "request",
          "source",
          "destination",
          "service_id",
          "operation",
        ])
          if (
            r[key] !== undefined &&
            r[key] !== null &&
            !["string", "number"].includes(typeof r[key])
          )
            throw Error("invalid field");
        for (const key of ["caller", "request", "source", "destination"])
          if (r[key] !== undefined) r[key] = String(r[key]);
        records.push({
          ...r,
          _id: "import-" + records.length,
          _file: file.name,
        });
      } catch (_) {
        invalid++;
      }
    }
  }
  records.sort((a, b) => recordTime(a) - recordTime(b));
  state.controller?.abort();
  state.generation++;
  state.busy = false;
  state.mode = "import";
  state.imported = records;
  state.meta = { invalid, files: names, root: names.join(", "), evicted: 0 };
  state.live = false;
  updateLive();
  state.services.clear();
  state.modules.clear();
  state.levels.clear();
  $("search").value = "";
  $("caller").value = "";
  $("request").value = "";
  $("after").value = "";
  $("before").value = "";
  $("source-title").textContent = "Imported files";
  $("return-live").hidden = false;
  renderImported();
  toast(`Opened ${records.length.toLocaleString()} records locally`);
}
function updateLive() {
  $("live-btn").classList.toggle("on", state.live);
  $("live-btn").setAttribute("aria-pressed", state.live);
  $("live-btn").querySelector("span").textContent = state.live
    ? "Live"
    : "Paused";
}
$("search").addEventListener("input", () => {
  clearTimeout(searchTimer);
  searchTimer = setTimeout(reload, 180);
});
for (const key of ["caller", "request", "after", "before", "limit"])
  $(key).addEventListener("change", reload);
$("advanced-btn").onclick = () => {
  $("advanced").hidden = !$("advanced").hidden;
  $("advanced-btn").setAttribute("aria-expanded", !$("advanced").hidden);
};
$("live-btn").onclick = () => {
  if (state.mode === "import") {
    toast("Imported files are a snapshot. Return to live files to follow.");
    return;
  }
  state.live = !state.live;
  updateLive();
  if (state.live) load(false);
  else updateConnection(true, "Connected · paused");
};
$("module-tint").onchange = () => {
  state.tint = $("module-tint").checked;
  document.body.classList.toggle("no-tint", !state.tint);
  renderRows();
};
$("clear-btn").onclick = async () => {
  if (state.clearing) return;
  state.clearing = true;
  $("clear-btn").disabled = true;
  state.generation++;
  state.controller?.abort();
  state.busy = false;
  try {
    if (state.mode === "live") {
      const response = await fetch("/api/records?limit=1");
      if (!response.ok) throw Error("Cannot clear view: server unavailable");
      const data = await response.json();
      state.since = data.now;
      state.cursor = 0;
    } else {
      state.imported = [];
    }
    state.records = [];
    $("close-detail").click();
    renderRows();
    toast("View cleared. Original log files are unchanged.");
  } catch (error) {
    toast(error.message);
  } finally {
    state.clearing = false;
    $("clear-btn").disabled = false;
    load(true);
  }
};
$("reset").onclick = () => {
  state.services.clear();
  state.modules.clear();
  state.levels.clear();
  for (const id of ["search", "caller", "request", "after", "before"])
    $(id).value = "";
  reload();
};
$("close-detail").onclick = () => {
  state.selected = null;
  $("inspector").hidden = true;
  for (const row of $("rows").children) row.classList.remove("selected");
};
$("trace-btn").onclick = () => {
  if (state.selected) followTrace(state.selected);
};
$("copy-btn").onclick = async () => {
  try {
    await navigator.clipboard.writeText($("raw").textContent);
    toast("JSON copied");
  } catch (_) {
    toast("Select and copy the JSON below.");
  }
};
$("import-btn").onclick = () => $("file-input").click();
$("file-input").onchange = () => {
  importFiles([...$("file-input").files]);
  $("file-input").value = "";
};
$("return-live").onclick = () => {
  state.mode = "live";
  state.since = null;
  state.imported = [];
  state.records = [];
  state.cursor = 0;
  state.live = true;
  $("source-title").textContent = "Local log directory";
  $("return-live").hidden = true;
  updateLive();
  $("reset").click();
};
$("export-btn").onclick = () => {
  if (state.mode === "live") {
    const link = document.createElement("a");
    link.href = "/api/export?" + query();
    link.download = "filtered-logs.jsonl";
    link.click();
    return;
  }
  const data =
    state.imported
      .filter(matches)
      .map((row) => {
        const copy = { ...row };
        delete copy._id;
        return JSON.stringify(copy);
      })
      .join("\n") + "\n";
  const url = URL.createObjectURL(
    new Blob([data], { type: "application/x-ndjson" }),
  );
  const a = document.createElement("a");
  a.href = url;
  a.download = "filtered-logs.jsonl";
  a.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
};
document.addEventListener("keydown", (event) => {
  if (event.key === "Escape") $("close-detail").click();
  if (
    event.key === "/" &&
    !["INPUT", "TEXTAREA"].includes(document.activeElement.tagName)
  ) {
    event.preventDefault();
    $("search").focus();
  }
});
setInterval(() => {
  if (state.live && state.mode === "live") load(false);
}, 1000);
load(true);
