#!/usr/bin/env python3
"""Makes app/src/main/assets/game-info.tsv: genre, players, year and developer of known games.

The app reads that file to sort your games into genres. It is already in the repository, so you
only need this script to refresh it:

    python scripts/make-game-info.py

The facts come from libretro-database (https://github.com/libretro/libretro-database, licence
CC BY-SA 4.0), pinned to one commit so that everyone gets the same file.
"""

import collections
import concurrent.futures
import pathlib
import re
import unicodedata
import urllib.parse
import urllib.request

COMMIT = "ebd053693daaf0b355afad39ef9a0d4d0c892f2f"
SOURCE = f"https://raw.githubusercontent.com/libretro/libretro-database/{COMMIT}/metadat"
OUTPUT = pathlib.Path(__file__).resolve().parent.parent / "app/src/main/assets/game-info.tsv"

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


def main() -> None:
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
