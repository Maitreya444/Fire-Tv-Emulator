# Khel

Play old games on your Fire TV Stick, with real controllers, alone or with a friend.

"Khel" means "game" in Hindi.

![The Home screen, with rows of games](docs/screenshots/home.jpg)

## What it can do

- **Play games from 6 consoles:** NES, SNES, Game Boy (and Color), Mega Drive, Master System and Game Gear.
- **Find games easily.** There are rows for each console, each type of game (platform, shooter,
  racing and more) and games for two players.
- **Search.** Type a few letters and the games show up right away. You can search for a game,
  a console, a type of game, a company or a year.
- **Get games from your own store.** Put games into a folder in your Google Drive. On the TV you see them in the
  Store. One press downloads a game, and you can play it. (For this you [build the app yourself](#build-the-app-yourself).)
- **Clean up in My Games.** See all games on your TV and how much space they need. Delete the ones you don't
  play any more.
- **Continue where you stopped.** The app saves your game when you leave.
- **Play with two controllers.** Bluetooth controllers work.
- **Play with a friend far away.** You get a code, your friend types it in, and you play the same game
  at two TVs. This is new, and works with NES games.
- **React fast.** The app is made so the game answers quickly when you press a button.

![The Store, with games to download](docs/screenshots/store.jpg)

| Download a game | My Games |
|---|---|
| ![A game while it is downloaded](docs/screenshots/store-game.jpg) | ![All games on the TV, and the free space](docs/screenshots/my-games.jpg) |
| **Search** | **Pick a type of game** |
| ![Searching for "mario"](docs/screenshots/search.jpg) | ![The Genres screen](docs/screenshots/genres.jpg) |
| **Continue your game** | **Play with a friend far away** |
| ![Continue or start again](docs/screenshots/continue.jpg) | ![The page to type a code](docs/screenshots/online-join.jpg) |
| **Menu inside a game** | **Settings** |
| ![The menu inside a game, with pictures of saved games](docs/screenshots/game-menu.jpg) | ![The Settings page](docs/screenshots/settings.jpg) |

**There are no games in this project.** You add your own. Please use only games you are allowed to use.

## What you need

- A Fire TV Stick with Fire OS 6 or newer. We tested on a Fire TV Stick (3rd gen) with Fire OS 7.
  Sticks with Vega OS can't run it.
- A game controller. The Fire TV remote can open games, but you need a controller to play them.
- A Windows, Mac or Linux computer on the same Wi-Fi, to copy your games to the stick.

## How to install

**[⬇ Download Khel.apk](https://github.com/Maitreya444/Fire-Tv-Emulator/releases/latest/download/Khel.apk)**: the
ready-made app for your Fire TV Stick. You don't have to build anything.

### Step 1: Allow new apps on the TV

1. Get the free app **Downloader** from the Amazon Appstore on your TV.
2. Go to **Settings → My Fire TV → About**. Press the middle button on your stick's name **7 times**.
   This opens a hidden menu.
3. Go back one step. Open **Developer options → Install unknown apps**, and turn on **Downloader**.
   (On Fire OS 6: turn on **Apps from Unknown Sources**.)

### Step 2: Install Khel

1. Open **Downloader** and type this address:

```
github.com/Maitreya444/Fire-Tv-Emulator/releases/latest/download/Khel.apk
```

2. When it is downloaded, choose **Install**, then **Open**.
3. If Khel asks to use your files, choose **Allow**. It needs this to find your games.

Is there a new version? Do step 2 again. Your games and saves stay.

### Step 3: Add your games

The app comes without games. You copy your own games to the stick with a computer on the same Wi-Fi.

1. On the TV, open **Settings → My Fire TV → Developer options** and turn on **ADB debugging**.
2. Go to **Settings → My Fire TV → About → Network** and write down the **IP address**. It looks like `192.168.1.20`.
3. On the computer, get Google's [Platform Tools](https://developer.android.com/tools/releases/platform-tools)
   and unzip them. Open PowerShell in that folder.
4. Type this, with your own IP address and your own games folder (on Mac or Linux: `./adb`):

```powershell
.\adb connect 192.168.1.20:5555
.\adb shell mkdir -p /sdcard/Khel/Games
.\adb push "C:\MyGames\." /sdcard/Khel/Games/
```

The first time, the TV asks if this is OK. Choose **Allow**, and type the last two lines again.

5. In Khel on the TV, go to **Settings → Look for new games**.

- **Files that work:** `.nes` `.sfc` `.smc` `.gb` `.gbc` `.md` `.gen` `.bin` `.sms` `.gg`, and `.zip` files
  with one of these inside.
- **Folders are fine.** For example, make one folder for each console.
- **Want pictures?** Put a `.png` or `.jpg` with the same name as the game into a folder called `images`,
  next to the game.
- **Game names matter.** The app uses the file name to find the year and type of the game.
  Names like `Contra (USA).zip` work best.
- **On sticks with Android 11 or newer,** use `/sdcard/Android/data/com.khel.app/files/Games/` instead.

## How to play

| To do this | Press this |
|---|---|
| Move around | Arrows on the controller or the remote |
| Open a game | A or START (on the remote: the middle button) |
| Search | Go to the 🔍 at the top left, press down, and pick letters |
| Search faster (controller) | X deletes a letter, Y makes a space |
| Download a game | Go to **Store** at the top, open a game, choose **Download** |
| Delete a game | Go to **My Games** at the top, open a game, choose **Delete from this TV** |
| Open Settings | MENU on the remote, or the gear at the top right |
| Open the menu inside a game | START + SELECT together, or HOME on the controller, or BACK |
| Leave a game | Open the menu, then choose **Quit** |

**Two players:** the first controller that presses a button is Player 1. The next one is Player 2.
You can swap them in the menu.

## Your own store

Put your games into a folder in your Google Drive. Then you can download them on the TV, without a computer.
It is free, and your folder stays private.

1. Open **Store** at the top. You see the games in your folder, with pictures.
   A ✓ means: this game is already on your TV.
2. Open a game and choose **Download**. You can go on looking for more games while it loads.
3. Choose **Play**. That's all.

New games in your folder show up in the Store by themselves. The first time, the Store needs up to a minute to look
through a large folder. After that it opens right away.

**No space left?** Open **My Games**. You see how much space your games need. Open a game and choose
**Delete from this TV**. Your saved game stays. So if you download the game again, you can continue where you stopped.

**Switch it on (only once):** you put a small script into your Google account, and
[build the app yourself](#build-the-app-yourself). [store/README.md](store/README.md) shows you how, step by step.
The ready-made app has no Store, because the Store is only for you.

> Your store's address and password are inside the app file you build. Whoever gets this file can download the
> games in that folder. So don't put it on the internet.

## Play with a friend far away

Your friend can sit in another city. Both of you play the same game, each at your own TV.

| 1. You get a code | 2. Your friend types it in |
|---|---|
| ![A code on the TV: 4E4R](docs/screenshots/online-code.jpg) | ![The page to type a code](docs/screenshots/online-join.jpg) |

1. Open a NES game for two players, for example Contra. Choose **Play online with a friend**.
2. Khel shows a code with 4 letters or numbers. Tell it to your friend, for example on the phone.
3. Your friend opens Khel, goes to the **two people** at the top, and types the code.
4. The game starts on both TVs. You are Player 1. Your friend is Player 2.

Khel doesn't send your voice. Stay on the phone to talk.

**Both of you need:**

- A Fire TV Stick with the same version of Khel. The ready-made app is fine for both.
- The same game file. Khel tells you if the files are different.
- A controller, and good internet.

**Good to know:**

- The game is saved on your TV, not on your friend's. Your friend's own saves stay as they are.
- The farther away your friend is, the later the game reacts to a button.
- Your two TVs talk to each other directly. So your friend's TV learns the internet address of your home.
  Play only with people you trust.

The ready-made app can do this right away. The two TVs find each other through our small free server. It is for
everybody. If too many people use it on one day, playing online stops until the next day.

### Your own server

Do you [build the app yourself](#build-the-app-yourself)? Then you make your own small server. It is free and needs
no credit card. Only one of you has to do this.

1. Make a free account at [Cloudflare](https://dash.cloudflare.com/sign-up).
2. Install [Node.js](https://nodejs.org/).
3. In PowerShell, inside the `Fire-Tv-Emulator` folder, type:

```powershell
cd server
npm install
npx wrangler login --scopes account:read user:read workers_scripts:write
npx wrangler deploy
cd ..
```

4. Your browser opens. Press **Allow**.
5. At the end you see an address, like `https://khel-rooms.your-name.workers.dev`. Open the file
   `local.properties` in the `Fire-Tv-Emulator` folder and add this line, with your own address:

```
khel.server=https://khel-rooms.your-name.workers.dev
```

   A new address can need a few minutes before it works.

6. Put the app you built on both sticks (build step 5).

Without this, the app works as before, and shows nothing about playing online.
[server/README.md](server/README.md) tells you more.

## Build the app yourself

You only need this to change the app, or if you want [your own store](#your-own-store): the ready-made app has none.
You do steps 1 to 4 only once.

### Build step 1: Install the tools

1. Install [Git](https://git-scm.com/downloads).
2. Install [Android Studio](https://developer.android.com/studio).
3. Open Android Studio. Go to **More Actions → SDK Manager → SDK Tools**.
4. Tick **NDK (Side by side)** and **CMake**. Press **Apply**.

We used NDK 27.0.12077973 and CMake 3.22.1. If a newer version gives errors, tick
**Show Package Details** and choose these.

### Build step 2: Get the code

Open PowerShell (on Mac or Linux: Terminal) and type:

```powershell
git clone --recurse-submodules --shallow-submodules https://github.com/Maitreya444/Fire-Tv-Emulator.git
cd Fire-Tv-Emulator
```

Now open the `Fire-Tv-Emulator` folder in Android Studio. Wait until it has finished loading.

### Build step 3: Build the emulators

An emulator is the part that acts like the old console. In PowerShell, inside the
`Fire-Tv-Emulator` folder, type:

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\build-cores.ps1
```

On Mac or Linux, type `./scripts/build-cores.sh` instead.

This takes a few minutes. It is done when you can type again and there is no error.

### Build step 4: Connect to the stick

On the TV:

1. Go to **Settings → My Fire TV → About**.
2. Press the middle button on your stick's name **7 times**. This opens a hidden menu.
3. Go back one step and open **Developer options**. Turn on **ADB debugging**.
4. Go to **About → Network** and write down the **IP address**. It looks like `192.168.1.20`.

On the computer, in PowerShell (use your own IP address):

```powershell
$env:Path += ";$env:LOCALAPPDATA\Android\Sdk\platform-tools"
adb connect 192.168.1.20:5555
```

The TV asks if this is OK. Choose **Allow**.

> If it says `adb` is not found, look in **Android Studio → SDK Manager** for the "Android SDK Location".
> `adb` is in the `platform-tools` folder there.

### Build step 5: Put the app on the stick

In Android Studio, pick your Fire TV Stick in the list at the top, then press the green **Run** button.
The app opens on your TV. If it asks to use your files, choose **Allow**. It needs this to find your games.

> Do you have the ready-made app on your stick? Uninstall it first: the TV doesn't accept yours as an update of it.
> The saves in it are deleted then.

## How the app is built

Think of the app as four parts that work together:

<img src="docs/screenshots/architecture.png" width="600" alt="Controller and games go to the screens, then the bridge, the engine and the emulators. The engine makes picture, sound and saved games.">

1. **The screens** are what you see: the library, the menus and Settings. This part also listens to the controllers.
2. **The bridge** carries messages between the screens and the engine. All messages use this one door,
   so problems are easy to find.
3. **The engine** is the heart. It starts a game, runs it at the right speed, and sends out picture and sound.
   It knows nothing about Android, so we can test it on a normal computer.
4. **The emulators** act like the old consoles. Other people made them, and we use them without changes:

| Console | Emulator |
|---|---|
| NES | [FCEUmm](https://github.com/libretro/libretro-fceumm) |
| SNES | [Snes9x 2010](https://github.com/libretro/snes9x2010) |
| Game Boy, Game Boy Color | [Gambatte](https://github.com/libretro/gambatte-libretro) |
| Mega Drive, Master System, Game Gear | [Genesis Plus GX](https://github.com/libretro/Genesis-Plus-GX) |

**What happens when you press a button?**

1. The controller sends the button to the stick.
2. The app works out which player pressed it, and tells the engine.
3. The emulator uses it for the very next picture of the game.
4. The TV shows that picture.

**And with a friend far away?** Both sticks run the whole game. They only tell each other which buttons
are pressed. That is very little, so it is quick. A few times a minute they check that both games are still the same.

**Where is everything?**

| Folder | What is in it |
|---|---|
| `app/` | The Android app: the screens and the bridge |
| `engine/` | The engine and its tests |
| `cores/` | The emulators |
| `server/` | The small server that helps two TVs find each other |
| `store/` | The small script that gives the app the games in your Google Drive |
| `third_party/` | Code from other people that the engine uses |
| `scripts/` | Helpers, for example to build the emulators |
| `docs/` | More about how it works, and the pictures on this page |

Do you write code? [docs/architecture.md](docs/architecture.md) has all the details, and how to run the tests.

## What works now

| Part | How it is going |
|---|---|
| Game library, search, saves, two controllers | Works on a real Fire TV Stick |
| NES, SNES, Game Boy, Mega Drive and Master System games | Work on a real Fire TV Stick |
| Game Gear games | Work in our tests on a computer. Not tried on a real stick yet |
| Store (with a real Google Drive folder) and My Games | Work on a real Fire TV Stick |
| Playing NES games with a friend far away | Works in our tests on a computer. Not tried on a real stick yet |
| Playing games of the other consoles with a friend far away | Not made yet |
| Sending games to the stick from a web page | Not made yet |

## Thank you

- The people who make the emulators above, and [libretro](https://www.libretro.com/).
- [libjuice](https://github.com/paullouisageneau/libjuice), which connects two homes (licence: MPL 2.0).
- The year and type of each game come from
  [libretro-database](https://github.com/libretro/libretro-database) (licence: CC BY-SA 4.0).
- The pictures in the Store come from [libretro-thumbnails](https://github.com/libretro-thumbnails/libretro-thumbnails).

**Please don't sell this app.** The makers of Genesis Plus GX and Snes9x don't allow that.
The games in the pictures belong to their owners.
