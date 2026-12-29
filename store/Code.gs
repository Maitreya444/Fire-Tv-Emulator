// Khel's store: gives the app the games in one folder of your Google Drive, and nothing else.
//
// It runs in your own Google account, so the folder can stay private. It only reads. Whoever asks
// needs the password below. How to set it up is in README.md, next to this file.

const PASSWORD = ''; // the same as khel.store.password in local.properties; without one it answers nobody
const FOLDER = ''; // the name of the folder with the games; empty: the folder with a star

const GAME = /^(?!readme\.).*\.(nes|unf|sfc|smc|gb|gbc|md|gen|sms|gg|bin|zip)$/i;
const PICTURE = /\.(png|jpe?g|webp)$/i;
const SIGNATURE = 32; // letters
const FOLDER_TYPE = 'application/vnd.google-apps.folder';
/** Nothing in these is for Khel. It would hide their games anyway (StoreGame.kt); this saves the time to look. */
const OTHER_FOLDERS = new RegExp(
  '^(arcade|mame.*|fba|fbneo|cps[123]|neogeo.*|naomi|atomiswave|n64|nintendo64|gba|gameboyadvance|virtualboy|n?ds|3ds|' +
    'gamecube|gc|wiiu?|switch|ps[x1-5p]|psvita|playstation.*|ppsspp|xbox.*|fds|sega32x|segacd|megacd|saturn|dreamcast|' +
    'sg1000|msx.*|atari.*|lynx|pcengine.*|tg16|wonderswan.*|ngpc?|dos|scummvm|bios|videos?|manuals?)$',
  'i',
);

/** Run this one in the editor: it asks for your permission, and then says what the app will see. */
function check() {
  const start = Date.now();
  const folder = storeFolder();
  const games = list(folder);
  const seconds = Math.ceil((Date.now() - start) / 1000);
  console.log(`Folder "${folder.getName()}": ${games.length} games, found in ${seconds} seconds.`);
  if (games.length > 0) {
    const smallest = games.reduce((a, b) => (b.size < a.size ? b : a));
    contents(smallest.id);
    console.log(`"${smallest.name}" can be downloaded.`);
  }
  if (!PASSWORD) console.log('There is no password yet, so the app gets no answer.');
}

/**
 * The app asks with {password, what: 'list'} or {password, what: 'file', id}. The answer is JSON,
 * or for a file its contents in Base64. Google always sends status 200, so what went wrong is in
 * the answer too: {error: '…'}. StoreServer.kt in the app is the other side of this.
 */
function doPost(request) {
  return ContentService.createTextOutput(answer(request.postData.contents));
}

function answer(question) {
  try {
    const { password, what, id } = JSON.parse(question);
    if (!PASSWORD || password !== PASSWORD) throw new Error('wrong password');
    if (what === 'list') return JSON.stringify({ games: list(storeFolder()) });
    if (what === 'file') return contents(id);
    throw new Error('unknown question');
  } catch (problem) {
    return JSON.stringify({ error: problem.message });
  }
}

function storeFolder() {
  const wanted = FOLDER ? `title = '${FOLDER.replace(/['\\]/g, '\\$&')}'` : 'starred = true';
  const found = all(DriveApp.searchFolders(`${wanted} and trashed = false`));
  if (found.length === 0) throw new Error('no folder');
  if (found.length > 1) {
    console.log(`Found: ${found.map((f) => f.getName()).join(', ')}. Write the name of one after FOLDER.`);
    throw new Error('several folders');
  }
  return found[0];
}

/** The games in the folder and all folders inside it. `folders` says in which one: ['nes']. */
function list(folder) {
  const folders = [{ id: folder.getId(), path: [] }];
  const files = [];
  for (const { id, path } of folders) {
    for (const item of itemsIn(id)) {
      if (item.mimeType !== FOLDER_TYPE) files.push({ ...item, path });
      else if (!OTHER_FOLDERS.test(item.name)) folders.push({ id: item.id, path: [...path, item.name] });
    }
  }

  // A game's picture has the same name, next to it or in images/.
  const pictures = new Map();
  const place = (path, name) => [...path, stem(name)].join('/').toLowerCase();
  for (const { id, name, path } of files.filter((f) => PICTURE.test(f.name))) {
    if (path.at(-1)?.toLowerCase() !== 'images') {
      pictures.set(place(path, name), id);
    } else if (!pictures.has(place(path.slice(0, -1), name))) {
      pictures.set(place(path.slice(0, -1), name), id);
    }
  }
  const sign = signer();
  return files
    .filter((f) => GAME.test(f.name))
    .map(({ id, name, path, size, createdTime }) => {
      const picture = pictures.get(place(path, name));
      return {
        id: sign(id),
        name,
        folders: path,
        size: Number(size),
        added: Date.parse(createdTime),
        picture: picture && sign(picture),
      };
    });
}

/**
 * DriveApp would ask Google about every single file. This gets up to 1000 with one question. It has
 * to be one folder at a time: if someone else shared the folder with you, Google finds nothing for
 * "in this folder or in that one".
 */
function itemsIn(folderId) {
  const items = [];
  let pageToken = null;
  do {
    const page = Drive.Files.list({
      q: `'${folderId}' in parents and trashed = false`,
      fields: 'nextPageToken, files(id, name, mimeType, size, createdTime)',
      pageSize: 1000,
      pageToken,
      supportsAllDrives: true,
      includeItemsFromAllDrives: true,
    });
    items.push(...page.files);
    pageToken = page.nextPageToken;
  } while (pageToken);
  return items;
}

function contents(signedId) {
  const id = signedId.slice(0, -SIGNATURE);
  if (signer()(id) !== signedId) throw new Error('not in the store');
  return Utilities.base64Encode(DriveApp.getFileById(id).getBlob().getBytes());
}

/**
 * The list has a signature after each id, and only files with the right one are given out. So your
 * other files stay yours, even if someone knows their id and the password. The key never leaves Google.
 */
function signer() {
  const properties = PropertiesService.getScriptProperties();
  let key = properties.getProperty('key');
  if (!key) {
    key = Utilities.getUuid() + Utilities.getUuid();
    properties.setProperty('key', key);
  }
  const hex = (byte) => (byte & 255).toString(16).padStart(2, '0');
  return (id) => id + Utilities.computeHmacSha256Signature(id, key).map(hex).join('').slice(0, SIGNATURE);
}

function stem(name) {
  return name.replace(/\.[^.]*$/, '');
}

function all(iterator) {
  const items = [];
  while (iterator.hasNext()) items.push(iterator.next());
  return items;
}
