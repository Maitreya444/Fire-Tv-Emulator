import assert from "node:assert/strict";
import { mkdirSync, mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { after, test } from "node:test";
import { idOf, runScript } from "../local/google.js";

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
write("Games/snes/hacks/Moon.sfc", "moon");
write("Games/snes/hacks/Moon.jpg", "picture of moon");
const games = join(drive, "Games");

const ask = (script, question) => script.post(JSON.stringify({ password: "secret", ...question }));
const store = (settings) => runScript({ folders: [games], drive, ...settings });

test("lists the games of the folder with a star, with their pictures", () => {
  const script = store();
  const { games: found } = JSON.parse(ask(script, { what: "list" }));
  assert.deepEqual(script.searches, ["starred = true and trashed = false"]);
  assert.deepEqual(
    found.map(({ name, folders, size }) => ({ name, folders, size })),
    [
      { name: "Homebrew.nes", folders: [], size: 8 },
      { name: "Knight (USA).zip", folders: ["nes"], size: 6 },
      { name: "Moon.sfc", folders: ["snes", "hacks"], size: 4 },
    ],
  );
  assert.equal(found[0].picture, undefined);
  assert.equal(found[1].picture, idOf(join(games, "nes", "images", "Knight (USA).PNG")));
  assert.equal(found[2].picture, idOf(join(games, "snes", "hacks", "Moon.jpg")));
  assert.ok(Math.abs(found[0].added - Date.now()) < 60_000);
});

test("gives out a game and its picture", () => {
  for (const [path, text] of [["Homebrew.nes", "homebrew"], ["snes/hacks/Moon.jpg", "picture of moon"]]) {
    const answer = ask(store(), { what: "file", id: idOf(join(games, ...path.split("/"))) });
    assert.equal(Buffer.from(answer, "base64").toString(), text);
  }
});

test("files outside the folder stay private", () => {
  const answer = ask(store(), { what: "file", id: idOf(join(drive, "tax 2026.zip")) });
  assert.deepEqual(JSON.parse(answer), { error: "not in the store" });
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
  assert.deepEqual(script.logged, [
    'Folder "Games": 3 games.',
    "There is no password yet, so the app gets no answer.",
  ]);
});
