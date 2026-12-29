// Runs the real server, with its real settings, in Cloudflare's local copy of its machines.
import assert from "node:assert/strict";
import { createServer } from "node:http";
import { after, before, test } from "node:test";
import { fileURLToPath } from "node:url";
import { createTestHarness } from "wrangler";

const GAME = { crc: "f6035030", console: "nes", title: "Contra" };
let server;
let relayRequests = 0;

// Stands in for Cloudflare's relay, which gives out passwords.
const relays = createServer((request, response) => {
  relayRequests++;
  assert.equal(request.url, "/id/credentials/generate-ice-servers");
  assert.equal(request.headers.authorization, "Bearer secret");
  response.writeHead(201, { "Content-Type": "application/json" });
  response.end(JSON.stringify({ iceServers: [{ urls: [] }, { urls: [], username: "u", credential: "p" }] }));
});

before(async () => {
  await new Promise((done) => relays.listen(0, "127.0.0.1", done));
  server = createTestHarness({
    workers: [
      {
        configPath: fileURLToPath(new URL("../wrangler.jsonc", import.meta.url)),
        vars: { TURN_API: `http://127.0.0.1:${relays.address().port}` },
        secrets: { TURN_KEY_ID: "id", TURN_KEY_API_TOKEN: "secret" },
      },
    ],
  });
  await server.listen();
});
after(async () => {
  await server.close();
  relays.close();
});

let visitors = 0;
/** A player at home, with an address of their own. */
function visitor() {
  const ip = `10.0.0.${++visitors}`;
  return async (method, path, { token, ...body } = {}) => {
    const headers = { "CF-Connecting-IP": ip, ...(token && { Authorization: `Bearer ${token}` }) };
    const init = method === "GET" || method === "DELETE" ? { method, headers } : { method, headers, body: JSON.stringify(body) };
    const response = await server.fetch(path, init);
    return { status: response.status, ...(await response.json()) };
  };
}

async function openRoom(host = visitor()) {
  const room = await host("POST", "/rooms", { game: GAME });
  assert.equal(room.status, 201);
  assert.equal((await host("PUT", `/rooms/${room.code}/description`, { token: room.token, description: "host" })).status, 200);
  return { host, ...room };
}

test("two players find each other", async () => {
  const { host, code, key, token, servers } = await openRoom();
  assert.match(code, /^[A-HJKMNP-Z2-9]{4}$/);
  assert.match(key, /^[0-9a-f]{16}$/);
  assert.equal(servers.stun.host, "stun.cloudflare.com");
  assert.equal(servers.relay, null);
  assert.equal((await host("GET", `/rooms/${code}/friend`, { token })).description, null);

  const guest = visitor();
  assert.deepEqual((await guest("GET", `/rooms/${code}`)).game, GAME);
  const joined = await guest("POST", `/rooms/${code}/join`);
  assert.equal(joined.status, 200);
  assert.deepEqual(joined.game, GAME);
  assert.equal(joined.key, key);
  assert.equal(joined.description, "host");
  assert.deepEqual(joined.servers.relay, { host: "turn.cloudflare.com", port: 3478, user: "u", password: "p" });
  assert.notEqual(joined.token, token);

  await guest("PUT", `/rooms/${code}/description`, { token: joined.token, description: "guest" });
  assert.equal((await host("GET", `/rooms/${code}/friend`, { token })).description, "guest");
  assert.equal((await guest("GET", `/rooms/${code}/friend`, { token: joined.token })).description, "host");
});

test("a room is for two", async () => {
  const { code } = await openRoom();
  assert.equal((await visitor()("POST", `/rooms/${code}/join`)).status, 200);
  assert.equal((await visitor()("GET", `/rooms/${code}`)).status, 409);
  assert.equal((await visitor()("POST", `/rooms/${code}/join`)).status, 409);
});

test("nobody joins before the host can be reached", async () => {
  const { code } = await visitor()("POST", "/rooms", { game: GAME });
  assert.equal((await visitor()("GET", `/rooms/${code}`)).status, 404);
  assert.equal((await visitor()("POST", `/rooms/${code}/join`)).status, 404);
});

test("only the players see or change a room", async () => {
  const { code } = await openRoom();
  const stranger = visitor();
  for (const token of [undefined, "wrong", "undefined"]) {
    assert.equal((await stranger("GET", `/rooms/${code}/friend`, { token })).status, 404);
    assert.equal((await stranger("PUT", `/rooms/${code}/description`, { token, description: "mine" })).status, 404);
    assert.equal((await stranger("DELETE", `/rooms/${code}`, { token })).status, 404);
  }
  assert.equal((await stranger("GET", `/rooms/${code}`)).status, 200);
});

test("the host can close the room", async () => {
  const { host, code, token } = await openRoom();
  assert.equal((await host("DELETE", `/rooms/${code}`, { token })).status, 200);
  assert.equal((await visitor()("GET", `/rooms/${code}`)).status, 404);
  assert.equal((await host("GET", `/rooms/${code}/friend`, { token })).status, 404);
});

test("nonsense is refused", async () => {
  const v = visitor();
  assert.equal((await v("GET", "/")).status, 404);
  assert.equal((await v("GET", "/rooms")).status, 405);
  assert.equal((await v("GET", "/rooms/k7p4")).status, 404);
  assert.equal((await v("GET", "/rooms/K7P40")).status, 404);
  assert.equal((await v("GET", "/rooms/K7P4/friend/x")).status, 404);
  assert.equal((await v("POST", "/rooms", {})).status, 400);
  assert.equal((await v("POST", "/rooms", { game: { ...GAME, crc: "x" } })).status, 400);
  assert.equal((await v("POST", "/rooms", { game: { ...GAME, title: "x".repeat(201) } })).status, 400);
  assert.equal((await v("POST", "/rooms", { game: GAME, more: "x".repeat(10_000) })).status, 413);
  const { code, token } = await openRoom();
  assert.equal((await v("PUT", `/rooms/${code}/description`, { token, description: "x".repeat(5001) })).status, 400);
  assert.equal((await v("PUT", `/rooms/${code}/description`, { token })).status, 400);
});

test("nobody can try all codes", async () => {
  const v = visitor();
  const answers = [];
  for (let i = 0; i < 40; i++) answers.push((await v("GET", "/rooms/AAAA")).status);
  assert.equal(answers[0], 404);
  assert.equal(answers.at(-1), 429);
});

test("the relay has a limit for each day, and rooms work without it", async () => {
  let last;
  for (let i = 0; i < 25; i++) {
    const { code } = await openRoom();
    last = await visitor()("POST", `/rooms/${code}/join`);
    assert.equal(last.status, 200);
  }
  assert.equal(last.servers.relay, null);
  assert.equal(relayRequests, 20);
});
