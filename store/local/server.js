// The store on this PC, to try the app without Google:
//
//     node store/local/server.js F:/ROMS/nes 8788 200    (the last one: at most 200 KB a second)
//     ./gradlew :app:installDebug -Pkhel.store=http://10.0.2.2:8788 -Pkhel.store.password=secret
import { createServer } from "node:http";
import { dirname, resolve } from "node:path";
import { setTimeout as wait } from "node:timers/promises";
import { constants, createGzip } from "node:zlib";
import { runScript } from "./google.js";

const [folder, port = 8788, speed = 100_000] = process.argv.slice(2);
const path = resolve(folder);
const script = runScript({ folders: [path], drive: dirname(path) });
const answers = new Map();

createServer(async (request, response) => {
  if (request.method === "GET") {
    // One time only, like Google's.
    const answer = answers.get(request.url);
    answers.delete(request.url);
    // Packed, and in pieces of an odd length: also like Google's.
    response.writeHead(answer === undefined ? 404 : 200, { "Content-Type": "text/plain", "Content-Encoding": "gzip" });
    const packed = createGzip({ flush: constants.Z_SYNC_FLUSH });
    packed.pipe(response);
    const step = 32 * 1024 + 1;
    for (let at = 0; at < (answer?.length ?? 0); at += step) {
      packed.write(answer.slice(at, at + step));
      await wait((step / 1024 / speed) * 1000);
    }
    return packed.end();
  }
  let question = "";
  for await (const part of request) question += part;
  const { what } = JSON.parse(question);
  const answer = script.post(question);
  console.log(what, answer.length, "letters", answer.startsWith("{") ? answer.slice(0, 60) : "");
  const once = `/echo/${Math.random()}`;
  answers.set(once, answer);
  // Google needs a moment too, and never answers a POST directly.
  await wait(700);
  response.writeHead(302, { Location: once }).end();
}).listen(port, "127.0.0.1", () => console.log(`${path} on port ${port}`));
