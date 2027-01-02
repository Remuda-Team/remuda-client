// The rules of the launcher window. This file knows nothing about the page and nothing about Neutralinojs.

export const DEFAULT_PORT = 30120;
export const MAX_RECENT = 5;

export const STAGES = [
  ["server", "Asking the server"],
  ["game", "Starting the game"],
  ["module", "Loading Remuda"],
  ["intro", "Waiting for the intro of the game"],
  ["world", "Loading the world"],
  ["session", "Starting the session"],
  ["in_world", "You are in the world"],
];

// Gives "host:port", or null. The result goes into a command, so only these characters are possible.
export function parseAddress(text) {
  const match = /^([a-z0-9](?:[a-z0-9.-]{0,251}[a-z0-9])?)(?::([0-9]{1,5}))?$/i.exec(text.trim());
  if (!match) return null;
  const host = match[1].toLowerCase();
  if (host.split(".").some((part) => part === "" || part.length > 63 || part.startsWith("-") || part.endsWith("-"))) return null;
  const numbers = host.split(".");
  if (/^[0-9.]+$/.test(host) && (numbers.length !== 4 || numbers.some((n) => Number(n) > 255))) return null;
  const port = match[2] === undefined ? DEFAULT_PORT : Number(match[2]);
  return port >= 1 && port <= 65535 ? `${host}:${port}` : null;
}

// The launcher program checks the name again, with the same rules as the server.
export function parseName(text) {
  const name = text.trim();
  const bytes = new TextEncoder().encode(name).length;
  return bytes >= 1 && bytes <= 32 && !/\p{C}/u.test(name) ? name : null;
}

// The output comes in pieces. Gives the complete lines, and keeps the rest for the next piece.
export function lineReader(onLine) {
  let rest = "";
  return (piece) => {
    const lines = (rest + piece).split(/\r?\n/);
    rest = lines.pop();
    for (const line of lines) {
      let value = null;
      try {
        value = JSON.parse(line);
      } catch {
        continue;  // not a line for the window
      }
      if (value && typeof value === "object") onLine(value);
    }
  };
}

export const begin = (address) => ({ address, step: 0, name: "", reason: "", state: "running" });

// The next state of the loading screen after one line of the launcher program.
export function next(now, line) {
  if (now.state !== "running") return now;
  if (typeof line.stage === "string") {
    const step = STAGES.findIndex(([name]) => name === line.stage);
    return step > now.step ? { ...now, step } : now;
  }
  if (typeof line.server === "string") return { ...now, name: line.server };
  if (Number.isInteger(line.result)) {
    if (line.result === 0) return { ...now, step: STAGES.length - 1, state: "done" };
    return { ...now, state: "failed", reason: typeof line.text === "string" && line.text ? line.text : "Remuda could not start." };
  }
  return now;
}

// The program ended. Without a result line, this is a failure too.
export const ended = (now) => (now.state === "running" ? { ...now, state: "failed", reason: "The Remuda program stopped. Try again." } : now);

export const addRecent = (list, address) => [address, ...list.filter((item) => item !== address)].slice(0, MAX_RECENT);

// The saved list comes from a file, so each address is checked again.
export function readRecent(text) {
  try {
    const list = JSON.parse(text);
    return Array.isArray(list) ? list.filter((item) => typeof item === "string" && parseAddress(item) === item).slice(0, MAX_RECENT) : [];
  } catch {
    return [];
  }
}
