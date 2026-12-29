# Khel's store

It gives the app the games in one folder of your Google Drive. It is a small script that runs in your own
Google account. It is free and needs no credit card.

- **Your folder stays private.** You don't have to share it.
- **The script only reads.** It can't change or delete anything in your Drive.
- **It gives out only that one folder**, and only to an app that knows your password.

## Put your games in Google Drive

1. Make a folder in [Google Drive](https://drive.google.com) and put your games into it.
2. Give the folder a star: right-click it, then **Organise → Add to starred**.

- **Files that work:** `.nes` `.sfc` `.smc` `.gb` `.gbc` `.md` `.gen` `.bin` `.sms` `.gg`, and `.zip` files
  with one of these inside. Not `.7z` or `.rar`. A file can be up to 32 MB.
- **Folders are fine.** For `.zip` files, make one folder for each console, for example `nes`, `snes`, `gb`,
  `megadrive`, `mastersystem` and `gamegear`. Then Khel knows the console before it downloads the game.
- **Pictures come by themselves** for most games. They come from the internet, by the name of the file. Names like
  `Contra (USA).zip` work best. You can also use your own: a `.png` or `.jpg` with the same name as the game,
  next to it or in a folder called `images`.

## Set up your store

You do this once, in the browser on your computer.

1. Think of a password. A long one with only letters and numbers is best. Don't use one you have somewhere else.
2. Open [script.google.com](https://script.google.com) with the Google account that has the folder. Press
   **New project**.
3. Delete everything in the editor. Paste everything from [Code.gs](Code.gs).
4. Near the top, write your password between the two `'`, like this:

```
const PASSWORD = 'your-password';
```

5. Press the gear (**Project Settings**) on the left and tick **Show "appsscript.json" manifest file in editor**.
   Go back to the editor (**< >** on the left) and open `appsscript.json`. Delete everything in it and paste
   everything from [appsscript.json](appsscript.json). It lets the script read your Drive, but not change it.
6. Press **Ctrl + S** to save. Open `Code.gs` again. Above the code, choose **check** in the list, and press **Run**.
7. Google asks for your permission. Press **Review permissions** and choose your account. Google says it hasn't
   verified this app. That is right: you made it yourself, just now. Press **Advanced**, then
   **Go to … (unsafe)**, then **Allow**.
8. Below the code you now see what the app will see, for example `Folder "Games": 120 games, found in 3 seconds.`
9. Press **Deploy → New deployment**. Press the gear and choose **Web app**. Set:
   - **Execute as:** Me
   - **Who has access:** Anyone. (The TV has no Google account. Your password keeps strangers out.)
10. Press **Deploy** and copy the **Web app URL**. It ends with `/exec`.

Now tell the app. Open the file `local.properties` in the main folder and add these two lines, with your
address and your password:

```
khel.store=https://script.google.com/macros/s/…/exec
khel.store.password=your-password
```

Build the app again and put it on the TV. You now see **Store** at the top.

`local.properties` is not in Git, so both stay with you. But they are inside the app you built. **Whoever gets
your app file can download the games in this folder.** So don't put that file on the internet.

## If something is wrong

| Khel or the script says | Do this |
|---|---|
| no folder | Give the folder with your games a star |
| several folders | More than one folder has a star. Write the name of the right one in the script: `const FOLDER = 'Games';` |
| Drive is not defined | Look at step 5: `appsscript.json` must have the text from this folder |
| their passwords are different | Write the same password in the script and in `local.properties` |
| the answer didn't come from the store | Look at step 9: **Anyone** must have access. And the address must end with `/exec` |

**After you change the script,** save it and press **Deploy → Manage deployments → ✎ → Version: New version → Deploy**.
Before that, the TV still gets the old one. The address stays the same.

**To close the store,** press **Deploy → Manage deployments → Archive**.

## Try it on your computer

`npm test` runs the tests. They run the real script, with a folder on your PC in place of Google Drive.

`node store/local/server.js C:/MyGames 8788` is a whole store on your PC, with the password `secret`. A virtual TV
on the same PC can use it:

```
./gradlew -Pkhel.store=http://10.0.2.2:8788 -Pkhel.store.password=secret assembleDebug
```

## Questions it answers

The app sends a `POST` with JSON. Google sends every answer with status 200, after sending the app on to a second
address, which works only once.

| Question | Answer |
|---|---|
| `{password, what: "list"}` | `{games: [{id, name, folders, size, added, picture}]}` |
| `{password, what: "file", id}` | the file, in Base64. Only files in the store's folder |
| anything that goes wrong | `{error: "…"}` |

Google stops a script that needs more than 6 minutes for one answer.
