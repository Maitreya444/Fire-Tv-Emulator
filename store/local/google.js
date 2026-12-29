// Stands in for Google: runs Code.gs with a folder on this PC as the Drive.
import { readFileSync, readdirSync, statSync } from "node:fs";
import { basename, dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import vm from "node:vm";

const CODE = readFileSync(fileURLToPath(new URL("../Code.gs", import.meta.url)), "utf8");

/** `folders`: the ones the search for a star, or for `name`, finds. `drive`: everything there is. */
export function runScript({ folders, drive, password = "secret", name = "" }) {
  const searches = [];
  const iterator = (items) => ({ hasNext: () => items.length > 0, next: () => items.shift() });
  const item = (path) => ({
    getId: () => idOf(path),
    getName: () => basename(path),
    getParents: () => iterator(path === drive ? [] : [item(dirname(path))]),
  });
  const file = (path) => ({
    ...item(path),
    getSize: () => statSync(path).size,
    getDateCreated: () => statSync(path).mtime,
    getBlob: () => ({ getBytes: () => readFileSync(path) }),
  });
  const inside = (path, wanted) =>
    readdirSync(path, { withFileTypes: true }).filter(wanted).map((entry) => join(path, entry.name));
  const folder = (path) => ({
    ...item(path),
    getFiles: () => iterator(inside(path, (e) => e.isFile()).map(file)),
    getFolders: () => iterator(inside(path, (e) => e.isDirectory()).map(folder)),
  });

  const context = vm.createContext({
    console: { log: (text) => context.logged.push(text) },
    logged: [],
    ContentService: { createTextOutput: (text) => text },
    DriveApp: {
      searchFolders: (query) => (searches.push(query), iterator(folders.map(folder))),
      getFileById: (id) => {
        const path = pathOf(id);
        if (!path.startsWith(drive)) throw new Error("no such file");
        return file(path);
      },
    },
    Utilities: { base64Encode: (bytes) => Buffer.from(bytes).toString("base64") },
  });
  const code = CODE.replace("const PASSWORD = ''", `const PASSWORD = ${JSON.stringify(password)}`)
    .replace("const FOLDER = ''", `const FOLDER = ${JSON.stringify(name)}`);
  vm.runInContext(code, context);
  return {
    searches,
    logged: context.logged,
    post: (contents) => context.doPost({ postData: { contents } }),
    check: () => context.check(),
  };
}

export const idOf = (path) => Buffer.from(path).toString("base64url");
const pathOf = (id) => Buffer.from(id, "base64url").toString();
