// Khel's store: gives the app the games in one folder of your Google Drive, and nothing else.
//
// It runs in your own Google account, so the folder can stay private. It only reads. Whoever asks
// needs the password below. How to set it up is in README.md, next to this file.

const PASSWORD = ''; // the same as khel.store.password in local.properties; without one it answers nobody
const FOLDER = ''; // the name of the folder with the games; empty: the folder with a star

const GAME = /\.(nes|unf|sfc|smc|gb|gbc|md|gen|sms|gg|bin|zip)$/i;
const PICTURE = /\.(png|jpe?g|webp)$/i;

/**
 * The app asks with {password, what: 'list'} or {password, what: 'file', id}. The answer is JSON,
 * or for a file its contents in Base64. Google always sends status 200, so what went wrong is in
 * the answer too: {error: '…'}. StoreServer.kt in the app is the other side of this.
 */
function doPost(request) {
  return ContentService.createTextOutput(answer(request.postData.contents));
}

/** Run this one in the editor: it asks for your permission, and then says what the app will see. */
function check() {
  const folder = storeFolder();
  console.log(`Folder "${folder.getName()}": ${list(folder).length} games.`);
  if (!PASSWORD) console.log('There is no password yet, so the app gets no answer.');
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

/** The games in `folder` and the folders inside it. `path` says which folders: ['nes']. */
function list(folder, path = []) {
  const files = all(folder.getFiles());
  const folders = all(folder.getFolders());
  // A game's picture has the same name, next to it or in images/.
  const pictures = new Map();
  if (files.some((f) => GAME.test(f.getName()))) {
    const images = folders.filter((f) => f.getName().toLowerCase() === 'images');
    for (const file of [...images.flatMap((f) => all(f.getFiles())), ...files]) {
      if (PICTURE.test(file.getName())) pictures.set(stem(file), file.getId());
    }
  }
  const games = files
    .filter((f) => GAME.test(f.getName()))
    .map((f) => ({
      id: f.getId(),
      name: f.getName(),
      folders: path,
      size: f.getSize(),
      added: f.getDateCreated().getTime(),
      picture: pictures.get(stem(f)),
    }));
  return games.concat(...folders.map((f) => list(f, [...path, f.getName()])));
}

function contents(id) {
  const file = DriveApp.getFileById(id);
  if (!isIn(file, storeFolder().getId())) throw new Error('not in the store');
  return Utilities.base64Encode(file.getBlob().getBytes());
}

/** Your other files stay yours, even if someone knows their id. */
function isIn(item, folderId) {
  return all(item.getParents()).some((parent) => parent.getId() === folderId || isIn(parent, folderId));
}

function stem(file) {
  return file.getName().replace(/\.[^.]*$/, '').toLowerCase();
}

function all(iterator) {
  const items = [];
  while (iterator.hasNext()) items.push(iterator.next());
  return items;
}
