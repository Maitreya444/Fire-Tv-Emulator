#!/usr/bin/env python3
"""Makes two lists of known games in app/src/main/assets:

- game-info.tsv: genre, players, year and developer. The app sorts your games into genres with it.
- title-pictures.tsv: the names of their title screens on https://thumbnails.libretro.com. The
  store shows those for games that are not on the TV yet. The pictures themselves are not here.

Both are already in the repository, so you only need this script to refresh them:

    python scripts/make-game-info.py

The facts come from libretro-database (https://github.com/libretro/libretro-database, licence
CC BY-SA 4.0), the names of the pictures from https://github.com/libretro-thumbnails. Both are
pinned, so that everyone gets the same files.
"""

import collections
import concurrent.futures
import json
import pathlib
import re
import unicodedata
import urllib.parse
import urllib.request

COMMIT = "ebd053693daaf0b355afad39ef9a0d4d0c892f2f"
SOURCE = f"https://raw.githubusercontent.com/libretro/libretro-database/{COMMIT}/metadat"
ASSETS = pathlib.Path(__file__).resolve().parent.parent / "app/src/main/assets"
OUTPUT = ASSETS / "game-info.tsv"
PICTURES_OUTPUT = ASSETS / "title-pictures.tsv"

# Console key (see Console in Games.kt) -> its lists. Of two games with one name, the first wins.
SYSTEMS = {
    "nes": ["Nintendo - Nintendo Entertainment System"],
    "snes": ["Nintendo - Super Nintendo Entertainment System"],
    "gb": ["Nintendo - Game Boy Color", "Nintendo - Game Boy"],
    "md": ["Sega - Mega Drive - Genesis"],
    "sms": ["Sega - Master System - Mark III"],
    "gg": ["Sega - Game Gear"],
}

# List -> the name of its value inside the file.
FACTS = {"genre": "genre", "maxusers": "users", "releaseyear": "releaseyear", "developer": "developer"}

# The database's genres -> the app's (see Genre in GameInfo.kt). Anything else has no genre.
GENRES = {
    "Platform": "platform",
    "Action": "action",
    "Adventure": "adventure",
    "Shoot'em Up": "shooter",
    "Shooter": "shooter",
    "Lightgun Shooter": "shooter",
    "Beat'em Up": "beatemup",
    "Beat 'em up": "beatemup",
    "Fighting": "fighting",
    "Racing": "racing",
    "Sports": "sports",
    "Sports with Animals": "sports",
    "Hunting and Fishing": "sports",
    "Role-playing (RPG)": "rpg",
    "Puzzle": "puzzle",
    "Thinking": "puzzle",
    "Strategy": "strategy",
    "Simulation": "simulation",
    "Board": "tabletop",
    "Card": "tabletop",
    "Quiz": "tabletop",
    "Gambling": "tabletop",
    "Pinball": "pinball",
    "Educational": "learning",
    "Music / Dancing": "music",
}

# List of title screens (see TitlePictures.kt) -> its repository, and the tree of its Named_Titles.
PICTURES = {
    "nes": ("Nintendo_-_Nintendo_Entertainment_System", "c9fb0a8d48f8c399a3306294eb95b449c208a6a8"),
    "snes": ("Nintendo_-_Super_Nintendo_Entertainment_System", "8dd45956ec14d3eaf5602917140235916e19b3d8"),
    "gbc": ("Nintendo_-_Game_Boy_Color", "f41dea73c9b0596689c2db4ee11aea07790e9b27"),
    "gb": ("Nintendo_-_Game_Boy", "3ffabb566a2fa53d09d7329e27dbd652011c51b0"),
    "md": ("Sega_-_Mega_Drive_-_Genesis", "7c7e130e65dbee75eb59211df3fc3cfe50f370ae"),
    "sms": ("Sega_-_Master_System_-_Mark_III", "fc331f29009f1ad4292b04b1212e76faba7d163e"),
    "gg": ("Sega_-_Game_Gear", "646172981399879b2e04514fea87fd3417417e39"),
}

# Of one game's title screens, the best is one from the first of these that is not marked as odd.
REGIONS = ["USA", "World", "Europe", "Japan"]
ODD = re.compile(r"\[|\((Beta|Proto|Demo|Sample|Pirate|Unl|Hack|Aftermarket|Program|Test)", re.I)


def title_key(name: str) -> str:
    """ "Legend of Zelda, The - A Link to the Past (USA)" -> "legendofzeldaalinktothepast".

    GameInfo.titleKey in Kotlin must do the same.
    """
    name = re.sub(r"\([^()]*\)|\[[^\[\]]*\]", " ", name)
    name = unicodedata.normalize("NFKD", name.replace("&", "and")).lower()
    name = re.sub(r", (the|an|a)(?= - |\s*$)", "", name.strip(), count=1)
    name = re.sub(r"^(the|an|a) ", "", name)
    return re.sub(r"[^a-z0-9]", "", name)


def download(fact: str, system: str) -> str:
    url = f"{SOURCE}/{fact}/{urllib.parse.quote(system)}.dat"
    with urllib.request.urlopen(url, timeout=60) as reply:
        return reply.read().decode("utf-8")


def read_list(text: str, value_name: str):
    """Yields (game name, value) from a clrmamepro list."""
    for block in re.findall(r"^game \((.*?)^\)", text, re.S | re.M):
        name = re.search(r'^\s*comment "(.*)"', block, re.M)
        value = re.search(rf'^\s*{value_name}\s+"?([^"\n]+)"?', block, re.M)
        if name and value:
            yield name[1], value[1].strip()


def picture_names(repository: str, tree: str) -> list[str]:
    url = f"https://api.github.com/repos/libretro-thumbnails/{repository}/git/trees/{tree}"
    with urllib.request.urlopen(url, timeout=60) as reply:
        files = json.load(reply)
    if files["truncated"]:
        raise RuntimeError(f"{repository}: the list is too long for one answer")
    # Some entries only point to another one. The picture server doesn't have most of those.
    is_picture = lambda f: f["path"].endswith(".png") and f["mode"] != "120000"
    return [f["path"].removesuffix(".png") for f in files["tree"] if is_picture(f)]


def make_pictures() -> None:
    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        lists = list(pool.map(lambda p: picture_names(*p), PICTURES.values()))

    def order(name: str):
        region = next((i for i, r in enumerate(REGIONS) if re.search(rf"\([^()]*\b{r}\b", name)), len(REGIONS))
        return bool(ODD.search(name)), region, len(name), name

    lines = []
    for system, names in zip(PICTURES, lists):
        best: dict[str, str] = {}
        for name in sorted(names, key=order):
            # "&", ":" and other signs that file names can't have are "_" there.
            for part in name.split(" ~ "):
                if title_key(part):
                    best.setdefault(title_key(part), name)
        lines += ["\t".join([system, key, name]) for key, name in sorted(best.items())]
        print(f"{system}: {len(best)} title screens")
    header = (
        "# Made by scripts/make-game-info.py from https://github.com/libretro-thumbnails.\n"
        "# system, title key, name of its title screen\n"
    )
    PICTURES_OUTPUT.write_text(header + "\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print(f"{PICTURES_OUTPUT.name}: {PICTURES_OUTPUT.stat().st_size / 1024:.0f} KB")


def main() -> None:
    make_pictures()
    wanted = [(fact, system) for fact in FACTS for systems in SYSTEMS.values() for system in systems]
    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        texts = dict(zip(wanted, pool.map(lambda w: download(*w), wanted)))

    lines = []
    for console, systems in SYSTEMS.items():
        games: dict[str, dict[str, str]] = {}
        for system in systems:
            votes = collections.defaultdict(collections.Counter)  # versions of a game can disagree
            for fact, value_name in FACTS.items():
                for name, value in read_list(texts[fact, system], value_name):
                    if fact == "genre":
                        value = GENRES.get(value, "")
                    value = value.replace("???", "").strip()  # "Sega ???": which studio is unknown
                    # "Sonic 3D Blast ~ Sonic 3D Flickies' Island" is one game with two names.
                    for part in name.split(" ~ "):
                        if value and title_key(part):
                            votes[title_key(part), fact][value] += 1
            found: dict[str, dict[str, str]] = {}
            for (key, fact), values in votes.items():
                # The first year is the year it came out; for the rest, what most versions say.
                best = min(values) if fact == "releaseyear" else values.most_common(1)[0][0]
                found.setdefault(key, {})[fact] = best
            for key, facts in found.items():
                games.setdefault(key, facts)
        for key, facts in sorted(games.items()):
            fields = [facts.get(fact, "").replace("\t", " ") for fact in FACTS]
            lines.append("\t".join([console, key, *fields]))
        print(f"{console}: {len(games)} games")

    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    header = (
        "# Made by scripts/make-game-info.py from libretro-database, licence CC BY-SA 4.0.\n"
        "# console, title key, genre, players, year, developer\n"
    )
    OUTPUT.write_text(header + "\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print(f"{OUTPUT.name}: {OUTPUT.stat().st_size / 1024:.0f} KB")


if __name__ == "__main__":
    main()
