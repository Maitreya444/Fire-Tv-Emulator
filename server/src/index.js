// The room server: brings two players together, and then has nothing more to do with their game.
//
//   POST   /rooms                    { game }         → { code, key, token, servers }
//   GET    /rooms/K7P4                                → { game }: which file the friend needs
//   POST   /rooms/K7P4/join                           → { game, key, token, servers, description }
//   PUT    /rooms/K7P4/description   { description }  how this player can be reached (see ice_link.h)
//   GET    /rooms/K7P4/friend                         → { description }: the other player's, or null
//   DELETE /rooms/K7P4                                the host doesn't want to wait any longer
//
// The last three need the token: "Authorization: Bearer <token>".
//
// It runs on Cloudflare's free plan. Every room is a Durable Object: a small
// object with its own storage, found by its name, the code.

import { DurableObject } from "cloudflare:workers";

const LETTERS = "ABCDEFGHJKMNPQRSTUVWXYZ3456789"; // without I, L, O, 0, 1 and 2: easy to mix up
const CODE_LENGTH = 4;
const CODE = new RegExp(`^[${LETTERS}]{${CODE_LENGTH}}$`);
const ROOM_LIFE_MS = 10 * 60 * 1000;

const LONGEST_BODY = 10_000;
const LONGEST_DESCRIPTION = 5_000; // libjuice makes at most 4096

const STUN = { host: "stun.cloudflare.com", port: 3478 };
// The relay is free up to 1,000 GB a month. A game needs about 0.04 GB an hour, so
// these limits are only there for people who want to use it for something else.
const RELAYS_A_DAY = 20;
const RELAY_LIFE_S = 4 * 60 * 60;

export default {
  async fetch(request, env) {
    try {
      return await route(request, env);
    } catch (error) {
      if (error instanceof Refusal) return answer(error.status, { error: error.message });
      console.error(error);
      return answer(500, { error: "server problem" });
    }
  },
};

class Refusal extends Error {
  constructor(status, message) {
    super(message);
    this.status = status;
  }
}

const answer = (status, body) => Response.json(body, { status, headers: { "Cache-Control": "no-store" } });

async function route(request, env) {
  const [, rooms, code, what, more] = new URL(request.url).pathname.split("/");
  if (rooms !== "rooms" || more !== undefined) throw new Refusal(404, "nothing here");
  const visitor = request.headers.get("CF-Connecting-IP") ?? "";
  await limit(env.VISITS, visitor);

  if (code === undefined) {
    if (request.method !== "POST") throw new Refusal(405, "wrong method");
    await limit(env.TRIES, visitor);
    return answer(201, await makeRoom(env, readGame(await readBody(request))));
  }

  if (!CODE.test(code)) throw new Refusal(404, "no such room");
  const room = env.ROOMS.getByName(code);
  const token = request.headers.get("Authorization")?.replace(/^Bearer /, "") ?? "";
  switch (`${request.method} ${what ?? ""}`) {
    case "GET ": {
      await limit(env.TRIES, visitor); // or someone could try all codes
      return answer(200, { game: checked(await room.look()) });
    }
    case "POST join": {
      await limit(env.TRIES, visitor);
      const joined = checked(await room.join());
      return answer(200, { ...joined, servers: { stun: STUN, relay: await relay(env) } });
    }
    case "PUT description": {
      const { description } = await readBody(request);
      if (typeof description !== "string" || !description || description.length > LONGEST_DESCRIPTION) {
        throw new Refusal(400, "bad description");
      }
      checked(await room.describe(token, description));
      return answer(200, {});
    }
    case "GET friend":
      return answer(200, { description: checked(await room.friend(token)).description });
    case "DELETE ":
      checked(await room.close(token));
      return answer(200, {});
    default:
      throw new Refusal(405, "wrong method");
  }
}

/** Rooms answer { refused: [status, message] } instead of throwing, which would be logged as a crash. */
function checked(result) {
  if (result.refused) throw new Refusal(...result.refused);
  return result;
}

async function limit(limiter, visitor) {
  const { success } = await limiter.limit({ key: visitor });
  if (!success) throw new Refusal(429, "too many requests");
}

async function readBody(request) {
  const text = await request.text();
  if (text.length > LONGEST_BODY) throw new Refusal(413, "too long");
  try {
    const body = JSON.parse(text);
    if (body && typeof body === "object") return body;
  } catch {
    // The same answer as for something that isn't an object.
  }
  throw new Refusal(400, "bad request");
}

function readGame({ game }) {
  const text = (value, longest) => typeof value === "string" && value.length > 0 && value.length <= longest;
  if (!game || !/^[0-9a-f]{8}$/i.test(game.crc) || !text(game.console, 20) || !text(game.title, 200)) {
    throw new Refusal(400, "bad game");
  }
  return { crc: game.crc, console: game.console, title: game.title };
}

async function makeRoom(env, game) {
  for (let i = 0; i < 10; i++) {
    const code = randomCode();
    const room = await env.ROOMS.getByName(code).open(game);
    if (room) return { code, ...room, servers: { stun: STUN, relay: null } };
  }
  throw new Refusal(503, "no free code");
}

function randomCode() {
  let code = "";
  while (code.length < CODE_LENGTH) {
    const [n] = crypto.getRandomValues(new Uint8Array(1));
    if (n < 256 - (256 % LETTERS.length)) code += LETTERS[n % LETTERS.length]; // every letter equally likely
  }
  return code;
}

const randomHex = (bytes) =>
  [...crypto.getRandomValues(new Uint8Array(bytes))].map((b) => b.toString(16).padStart(2, "0")).join("");

/**
 * A way around, for homes that can't reach each other. One player having it is enough. Null if
 * it isn't set up or today's are used up: most homes don't need it.
 */
async function relay(env) {
  if (!env.TURN_KEY_ID || !env.TURN_KEY_API_TOKEN) return null;
  if (!(await env.BUDGET.getByName("relay").take(RELAYS_A_DAY))) return null;
  const response = await fetch(`${env.TURN_API}/${env.TURN_KEY_ID}/credentials/generate-ice-servers`, {
    method: "POST",
    headers: { Authorization: `Bearer ${env.TURN_KEY_API_TOKEN}`, "Content-Type": "application/json" },
    body: JSON.stringify({ ttl: RELAY_LIFE_S }),
  });
  if (!response.ok) {
    console.error("no relay:", response.status);
    return null;
  }
  const { iceServers } = await response.json();
  const server = iceServers?.find((s) => s.username && s.credential);
  return server
    ? { host: "turn.cloudflare.com", port: 3478, user: server.username, password: server.credential }
    : null;
}

export class Room extends DurableObject {
  static NONE = { refused: [404, "no such room"] };

  /** Null if this code is in use. */
  async open(game) {
    if (await this.ctx.storage.get("room")) return null;
    const key = randomHex(8);
    const token = randomHex(16);
    await this.ctx.storage.put("room", { game, key, host: { token, description: null }, guest: null });
    await this.ctx.storage.setAlarm(Date.now() + ROOM_LIFE_MS);
    return { key, token };
  }

  async look() {
    const room = await this.ctx.storage.get("room");
    if (!room?.host.description) return Room.NONE;
    return room.guest ? { refused: [409, "someone else has joined"] } : room.game;
  }

  async join() {
    const game = await this.look();
    if (game.refused) return game;
    const room = await this.ctx.storage.get("room");
    room.guest = { token: randomHex(16), description: null };
    await this.ctx.storage.put("room", room);
    return { game, key: room.key, token: room.guest.token, description: room.host.description };
  }

  async describe(token, description) {
    const room = await this.ctx.storage.get("room");
    const player = this.#player(room, token);
    if (!player) return Room.NONE;
    player.description = description;
    await this.ctx.storage.put("room", room);
    return {};
  }

  async friend(token) {
    const room = await this.ctx.storage.get("room");
    const player = this.#player(room, token);
    if (!player) return Room.NONE;
    return { description: (player === room.host ? room.guest : room.host)?.description ?? null };
  }

  async close(token) {
    if (!this.#player(await this.ctx.storage.get("room"), token)) return Room.NONE;
    await this.alarm();
    return {};
  }

  async alarm() {
    await this.ctx.storage.deleteAlarm();
    await this.ctx.storage.deleteAll();
  }

  #player(room, token) {
    return [room?.host, room?.guest].find((p) => p && p.token === token);
  }
}

export class Budget extends DurableObject {
  /** One of today's `most`. False: they are used up. */
  async take(most) {
    const today = new Date().toISOString().slice(0, 10);
    const { day, used } = (await this.ctx.storage.get("budget")) ?? {};
    const before = day === today ? used : 0;
    if (before >= most) return false;
    await this.ctx.storage.put("budget", { day: today, used: before + 1 });
    return true;
  }
}
