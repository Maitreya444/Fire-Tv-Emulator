# Khel's room server

It brings two players together. One gets a code, the other types it in, and the server tells each of
them how to reach the other. The game itself does not go through it.

It runs on [Cloudflare Workers](https://workers.cloudflare.com/) and fits in the free plan. You need no
credit card. A free server can answer 100,000 questions a day. While you wait for your friend, your TV asks
about 40 a minute. Once the game runs, it asks nothing.

## Set up your own

You do this once. You need [Node.js](https://nodejs.org/) (22.19 or newer) and a free
[Cloudflare account](https://dash.cloudflare.com/sign-up).

In PowerShell or a terminal, inside the `server` folder:

```
npm install
npx wrangler login --scopes account:read user:read workers_scripts:write
npx wrangler deploy
```

The second line opens your browser. Press **Allow** there. The third line ends with the address of your
server, for example `https://khel-rooms.your-name.workers.dev`. A new address can need a few minutes before it works.

Now tell the app. Open the file `local.properties` in the main folder and add this line, with your address:

```
khel.server=https://khel-rooms.your-name.workers.dev
```

Build the app again and put it on **both** TVs. `local.properties` is not in Git, so your address stays with you.

## When two homes can't reach each other

Some internet connections, mostly mobile ones, let nobody in. Then a relay can pass the game on. It is
optional. Cloudflare gives 1,000 GB each month for free, and an hour of playing needs about 0.04 GB.

1. In the Cloudflare dashboard, open **Realtime → TURN Server** and create a key.
2. Give it to your server:

```
npx wrangler secret put TURN_KEY_ID
npx wrangler secret put TURN_KEY_API_TOKEN
```

The server gives out at most 20 relays a day, so nobody can use up your free share.

## Try it on your computer

`npm test` runs the tests. `npm start` runs the server at `http://127.0.0.1:8787`, only for this computer.
A virtual TV on the same computer reaches it at `http://10.0.2.2:8787`:

```
./gradlew -Pkhel.server=http://10.0.2.2:8787 assembleDebug
```

[tools/desktop-runner/friend.sh](../tools/desktop-runner/friend.sh) is a friend that plays by itself.

## Questions it answers

| Question | Who asks | Answer |
|---|---|---|
| `POST /rooms` `{game: {crc, console, title}}` | host | `{code, token, key, servers}` |
| `PUT /rooms/CODE/description` `{description}` | both, with token | |
| `GET /rooms/CODE` | guest | `{game}`. 404: no such room. 409: somebody joined already |
| `POST /rooms/CODE/join` | guest | `{game, token, key, servers, description}` |
| `GET /rooms/CODE/friend` | both, with token | `{description}`, `null` until the friend is there |
| `DELETE /rooms/CODE` | both, with token | |

- The token goes into `Authorization: Bearer …`.
- A room lives for 10 minutes, or until the game has started.
- A visitor gets 20 tries at codes a minute, and 200 questions in all.
- The description contains the internet address of a player's home. The other player needs it. The server
  forgets it with the room.
