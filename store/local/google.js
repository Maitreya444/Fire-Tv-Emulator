// Stands in for Google: runs Code.gs with a folder on this PC as the Drive.
import { createHmac, randomUUID } from "node:crypto";
import { readFileSync, readdirSync, statSync } from "node:fs";
import { basename, join } from "node:path";
import { fileURLToPath } from "node:url";
import vm from "node:vm";

const CODE = readFileSync(fileURLToPath(new URL("../Code.gs", import.meta.url)), "utf8");

/**
 * `folders`: the ones the search for a star, or for `name`, finds. `drive`: everything there is.
 * `most`: how many files Google sends in one answer.
 */
export function runScript({ folders, drive, password = "secret", name = "", most = 1000 }) {
  const searches = [];
  const questions = [];
  const iterator = (items) => ({ hasNext: () => items.length > 0, next: () => items.shift() });
  const item = (path) => ({
    getId: () => idOf(path),
    getName: () => basename(path),
  });
  const file = (path) => ({
    ...item(path),
    getBlob: () => ({ getBytes: () => readFileSync(path) }),
  });
  /** Like the Drive API, version 3: size is text, and folders have none. */
  const itemsIn = (path) =>
    readdirSync(path, { withFileTypes: true }).map((entry) => {
      const { size, mtime } = statSync(join(path, entry.name));
      const about = { id: idOf(join(path, entry.name)), name: entry.name, createdTime: mtime.toISOString() };
      return entry.isDirectory()
        ? { ...about, mimeType: "application/vnd.google-apps.folder" }
        : { ...about, mimeType: "application/octet-stream", size: String(size) };
    });
  const answers = new Map();
  const properties = new Map();

  const context = vm.createContext({
    console: { log: (text) => context.logged.push(text) },
    logged: [],
    ContentService: { createTextOutput: (text) => text },
    DriveApp: {
      searchFolders: (query) => (searches.push(query), iterator(folders.map(item))),
      getFileById: (id) => {
        const path = pathOf(id);
        if (!path.startsWith(drive)) throw new Error("no such file");
        return file(path);
      },
    },
    Drive: {
      Files: {
        list: ({ q, pageSize, pageToken }) => {
          questions.push(q);
          // Google finds nothing for several folders at once, if they are someone else's.
          const [, id] = q.match(/^'([^']+)' in parents and trashed = false$/) ?? [];
          const rest = pageToken ? answers.get(pageToken) : id ? itemsIn(pathOf(id)) : [];
          const files = rest.slice(0, Math.min(most, pageSize));
          if (files.length === rest.length) return { files };
          const nextPageToken = `page ${answers.size}`;
          answers.set(nextPageToken, rest.slice(files.length));
          return { files, nextPageToken };
        },
      },
    },
    Utilities: {
      base64Encode: (bytes) => Buffer.from(bytes).toString("base64"),
      getUuid: randomUUID,
      // Google's bytes go from -128 to 127.
      computeHmacSha256Signature: (text, key) => [...new Int8Array(createHmac("sha256", key).update(text).digest())],
    },
    PropertiesService: {
      getScriptProperties: () => ({
        getProperty: (name) => properties.get(name) ?? null,
        setProperty: (name, value) => properties.set(name, value),
      }),
    },
  });
  const code = CODE.replace("const PASSWORD = ''", `const PASSWORD = ${JSON.stringify(password)}`)
    .replace("const FOLDER = ''", `const FOLDER = ${JSON.stringify(name)}`);
  vm.runInContext(code, context);
  return {
    searches,
    questions,
    logged: context.logged,
    post: (contents) => context.doPost({ postData: { contents } }),
    check: () => context.check(),
  };
}

export const idOf = (path) => Buffer.from(path).toString("base64url");
export const pathOf = (id) => Buffer.from(id, "base64url").toString();
