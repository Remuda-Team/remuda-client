import { STAGES, addRecent, begin, ended, lineReader, next, parseAddress, parseName, readRecent } from "./launch.mjs";

const $ = (id) => document.getElementById(id);
const app = window.Neutralino;
const RECENT = "recentServers", PLAYER = "playerName";
let recent = [];
let now = null;

function show(view) {
  $("connect").hidden = view !== "connect";
  $("loading").hidden = view !== "loading";
}

// Text from a server or a file goes to the page only through textContent.
function drawRecent() {
  $("recent").hidden = recent.length === 0;
  $("servers").replaceChildren(...recent.map((address) => {
    const button = document.createElement("button");
    button.type = "button";
    button.textContent = address;
    button.addEventListener("click", () => connect(address));
    const item = document.createElement("li");
    item.append(button);
    return item;
  }));
}

function drawLoading() {
  $("server").textContent = now.name || now.address;
  $("stage").textContent = now.state === "failed" ? "Remuda did not connect" : STAGES[now.step][1];
  $("reason").textContent = now.reason;
  $("back").hidden = now.state === "running";
  $("steps").className = now.state;
  $("steps").replaceChildren(...STAGES.map((_, i) => {
    const item = document.createElement("li");
    const passed = i < now.step || now.state === "done";
    item.className = passed ? "done" : i === now.step ? "now" : "";
    return item;
  }));
  if (now.state === "failed") $("back").focus();
}

function update(state) {
  now = state;
  drawLoading();
}

async function connect(address) {
  if (now?.state === "running") return;
  const player = parseName($("player").value);
  $("player").setAttribute("aria-invalid", String(!player));
  if (!player) {
    $("error").textContent = "Type a player name with 1 to 32 characters.";
    return $("player").focus();
  }
  app.storage.setData(PLAYER, player).catch(() => {});
  recent = addRecent(recent, address);
  drawRecent();
  app.storage.setData(RECENT, JSON.stringify(recent)).catch(() => {});
  update(begin(address));
  show("loading");
  const attempt = now;
  const read = lineReader((line) => update(next(now, line)));
  let id = null;
  const early = [];
  const onEvent = ({ detail }) => {
    if (id === null) return early.push(detail);
    if (detail.id !== id) return;
    if (detail.action === "stdOut") read(detail.data);
    if (detail.action === "exit") {
      app.events.off("spawnedProcess", listener);
      update(ended(now));
    }
  };
  const listener = (event) => onEvent(event);
  await app.events.on("spawnedProcess", listener);
  try {
    // parseAddress permits only letters, digits, dots, hyphens and one colon.
    const program = await app.os.spawnProcess(`"${window.NL_PATH}/remuda-launch.exe" --json --server ${address} --name-from-input`);
    id = program.id;
    // Neutralinojs 6.11 cannot start a program with extra environment values on Windows, so the name goes to the input.
    await app.os.updateSpawnedProcess(id, "stdIn", `${player}\n`);
    early.splice(0).forEach((detail) => onEvent({ detail }));
  } catch {
    app.events.off("spawnedProcess", listener);
    if (now.address === attempt.address) update({ ...now, state: "failed", reason: "The file remuda-launch.exe did not start. Install Remuda again." });
  }
}

$("form").addEventListener("submit", (event) => {
  event.preventDefault();
  const address = parseAddress($("address").value);
  $("error").textContent = address ? "" : "Type an address such as play.example.com or 192.168.1.20:30120.";
  $("address").setAttribute("aria-invalid", String(!address));
  if (address) connect(address);
  else $("address").focus();
});
$("back").addEventListener("click", () => {
  show("connect");
  $("address").focus();
});

app.init();
app.events.on("windowClose", () => app.app.exit());
recent = readRecent(await app.storage.getData(RECENT).catch(() => "[]"));
drawRecent();
$("address").value = recent[0] ?? "";
$("player").value = await app.storage.getData(PLAYER).catch(() => "");
$($("player").value ? "address" : "player").focus();
