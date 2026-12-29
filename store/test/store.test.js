import assert from "node:assert/strict";
import { mkdirSync, mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { after, test } from "node:test";
import { idOf, pathOf, runScript } from "../local/google.js";

const drive = mkdtempSync(join(tmpdir(), "khel-store-"));
after(() => rmSync(drive, { recursive: true }));

const write = (path, text) => {
  mkdirSync(join(drive, path, ".."), { recursive: true });
  writeFileSync(join(drive, path), text);
};
write("tax 2026.zip", "private");
write("Games/Homebrew.nes", "homebrew");
write("Games/nes/Knight (USA).zip", "knight");
write("Games/nes/images/Knight (USA).PNG", "picture of knight");
write("Games/nes/notes.txt", "not a game");
write("Games/README.md", "not a Mega Drive game");
write("Games/snes/hacks/Moon.sfc", "moon");
write("Games/snes/hacks/Moon.jpg", "picture of moon");
const games = join(drive, "Games");

const ask = (script, question) => script.post(JSON.stringify({ password: "secret", ...question }));
/** Without the signature. */
const fileOf = (id) => pathOf(id.slice(0, -32));
const store = (settings) => runScript({ folders: [games], drive, ...settings });

test("lists the games of the folder with a star, with their pictures", () => {
  const script = store();
  const { games: found } = JSON.parse(ask(script, { what: "list" }));
  assert.deepEqual(script.searches, ["starred = true and trashed = false"]);
  found.sort((a, b) => a.name.localeCompare(b.name));
  assert.deepEqual(
    found.map(({ name, folders, size }) => ({ name, folders, size })),
    [
      { name: "Homebrew.nes", folders: [], size: 8 },
      { name: "Knight (USA).zip", folders: ["nes"], size: 6 },
      { name: "Moon.sfc", folders: ["snes", "hacks"], size: 4 },
    ],
  );
  assert.equal(found[0].picture, undefined);
  assert.equal(fileOf(found[1].picture), join(games, "nes", "images", "Knight (USA).PNG"));
  assert.equal(fileOf(found[2].picture), join(games, "snes", "hacks", "Moon.jpg"));
  assert.match(found[2].picture, /^[A-Za-z0-9_-]+$/); // what the app expects
  assert.ok(Math.abs(found[0].added - Date.now()) < 60_000);
});

test("a list in many pieces, of many folders, is complete", () => {
  for (let i = 0; i < 70; i++) write(`Many/${i}/Game ${i}.gb`, "game");
  const script = store({ folders: [join(drive, "Many")], most: 7 });
  const { games: found } = JSON.parse(ask(script, { what: "list" }));
  assert.equal(new Set(found.map((g) => g.name)).size, 70);
  assert.ok(found.every((g) => g.name === `Game ${g.folders[0]}.gb`));
  // The folder comes in 10 pieces, and each of the 70 folders in it in one.
  assert.equal(script.questions.length, 80);
});

test("a picture next to the game comes before one in images", () => {
  write("Two/Star.nes", "star");
  write("Two/images/Star.png", "far");
  write("Two/Star.png", "near");
  const { games: found } = JSON.parse(ask(store({ folders: [join(drive, "Two")] }), { what: "list" }));
  assert.equal(fileOf(found[0].picture), join(drive, "Two", "Star.png"));
});

test("gives out a game and its picture", () => {
  const script = store();
  const { games: found } = JSON.parse(ask(script, { what: "list" }));
  const moon = found.find((g) => g.name === "Moon.sfc");
  const get = (id) => Buffer.from(ask(script, { what: "file", id }), "base64").toString();
  assert.equal(get(moon.id), "moon");
  assert.equal(get(moon.picture), "picture of moon");
});

test("files outside the folder stay private", () => {
  const script = store();
  const { games: found } = JSON.parse(ask(script, { what: "list" }));
  const id = idOf(join(drive, "tax 2026.zip"));
  const otherSignature = found[0].id.slice(-32);
  for (const guess of [id, id + "0".repeat(32), id + otherSignature, found[0].id.slice(0, -1), ""]) {
    assert.deepEqual(JSON.parse(ask(script, { what: "file", id: guess })), { error: "not in the store" });
  }
});

test("doesn't look into folders of machines Khel doesn't have", () => {
  write("Mixed/psx/Racer.zip", "racer");
  write("Mixed/PSP/images/Racer.png", "racer");
  write("Mixed/snes/Racer.zip", "racer");
  const script = store({ folders: [join(drive, "Mixed")] });
  const { games: found } = JSON.parse(ask(script, { what: "list" }));
  assert.deepEqual(found.map((g) => g.folders), [["snes"]]);
  assert.equal(script.questions.length, 2);
});

test("needs the right password, and answers nobody before there is one", () => {
  const wrong = { error: "wrong password" };
  assert.deepEqual(JSON.parse(ask(store(), { password: "guess", what: "list" })), wrong);
  assert.deepEqual(JSON.parse(ask(store(), { password: undefined, what: "list" })), wrong);
  assert.deepEqual(JSON.parse(ask(store({ password: "" }), { password: "", what: "list" })), wrong);
});

test("a folder can be chosen by its name", () => {
  const script = store({ name: "Dad's games" });
  ask(script, { what: "list" });
  assert.deepEqual(script.searches, ["title = 'Dad\\'s games' and trashed = false"]);
});

test("says what is wrong with the folder or the question", () => {
  const error = (script, question) => JSON.parse(ask(script, question)).error;
  assert.equal(error(store({ folders: [] }), { what: "list" }), "no folder");
  assert.equal(error(store({ folders: [games, drive] }), { what: "list" }), "several folders");
  assert.equal(error(store(), { what: "delete" }), "unknown question");
  assert.ok(JSON.parse(store().post("not JSON")).error);
});

test("the check in the editor tells what the app will see", () => {
  const script = store({ password: "" });
  script.check();
  assert.match(script.logged[0], /^Folder "Games": 3 games, found in \d seconds\.$/);
  assert.equal(script.logged[1], '"Moon.sfc" can be downloaded.');
  assert.equal(script.logged[2], "There is no password yet, so the app gets no answer.");
});
