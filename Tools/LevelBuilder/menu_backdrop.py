# The main menu's backdrop from a level's scene (the shooter's plan, Phase 7.2.3; the user: "the objects and the terrain
# in MainMenu scene are still old (from the Greybox scene)... should be updated to objects and terrain from the Base
# scene"): copies what is seen of the level (its models, the terrain and its foliage, the sky and the sun) from the
# level's scene into the menu's, without what plays (scripts, colliders, bodies, sounds, the navmesh's areas and links,
# the guards, the player, the HUD). Run it again after the level changes.
#
#   python Tools/LevelBuilder/menu_backdrop.py Projects/Outpost/Scenes/Base.mscene Projects/Outpost/Scenes/MainMenu.mscene
#
# From the level's scene: the entities under the roots named in ROOTS (the builder's level, the terrain, the valley's
# cliff rocks), and the Environment and the Sun (they replace the menu's: the same sky and light as the game's). In the
# menu's scene: the entities of the old backdrop (IDs from LEVEL_IDS: the builder's) go, the copies take their place
# after the Sun; the menu's own entities (its camera, its UI) stay. The copies keep their IDs (the builder's 60000..,
# the valley's 70000.., its rocks' 72000..).

import re
import sys

ROOTS = ("Level_Base", "Valley Terrain", "Valley")  # (the Valley: its cliff's rocks)
LEVEL_IDS = 60000                 # the menu's entities from here up are the backdrop's
SEEN = {"Model", "Terrain", "Foliage", "Prefab", "Tags"}  # the components kept (Tags: the terrain's)
SKY = ("Environment", "Sun")


def read(path):
    with open(path, encoding="utf-8", newline="") as f:
        text = f.read()
    newline = "\r\n" if "\r\n" in text else "\n"
    text = text.replace("\r\n", "\n")
    head, body = text.split("\nEntities:\n", 1)
    blocks = re.split(r"\n(?=  - ID: )", "\n" + body)
    entities = []
    for b in blocks:
        b = b.strip("\n")
        if not b.startswith("  - ID: "):
            continue
        entities.append({
            "id": int(re.match(r"  - ID: (\d+)", b).group(1)),
            "name": re.search(r"^    Name: (.*)$", b, re.M).group(1).strip(),
            "parent": int(re.search(r"^    Parent: (\d+)$", b, re.M).group(1)),
            "text": b,
        })
    return head, entities, newline


def components(text):
    return [c for c in re.findall(r"^    ([A-Z]\w*):", text, re.M) if c not in ("Name", "Parent", "Transform")]


def strip(text):
    """The entity without the components it isn't seen by (a component: its line at four spaces and the deeper ones)"""
    out, skipping = [], False
    for line in text.split("\n"):
        m = re.match(r"^    ([A-Z]\w*):", line)
        if m:
            skipping = m.group(1) not in SEEN and m.group(1) not in ("Name", "Parent", "Transform")
        elif not line.startswith("      "):
            skipping = False
        if not skipping:
            out.append(line)
    return "\n".join(out)


def main():
    if len(sys.argv) != 3:
        raise SystemExit("menu_backdrop.py: <the level's scene> <the menu's scene>")
    _, level, _ = read(sys.argv[1])
    head, menu, newline = read(sys.argv[2])

    by_id = {e["id"]: e for e in level}
    children = {}
    for e in level:
        children.setdefault(e["parent"], []).append(e["id"])
    roots = [e["id"] for e in level if e["parent"] == 0 and e["name"] in ROOTS]
    if len(roots) != len(ROOTS):
        raise SystemExit(f"menu_backdrop.py: the level's scene has {', '.join(by_id[r]['name'] for r in roots)} of {', '.join(ROOTS)}")

    # The roots' trees, depth first (a parent before its children, as the scene writes them); an entity that keeps
    # nothing seen and has nothing seen under it goes (a door's Nav Area, a lift's Nav Link, a valley's wall)
    def seen(i):
        return bool(set(components(by_id[i]["text"])) & SEEN) or any(seen(k) for k in children.get(i, []))

    copied = []

    def walk(i, top):
        if not top and not seen(i):
            return
        copied.append(strip(by_id[i]["text"]))
        for k in children.get(i, []):
            walk(k, False)

    for r in roots:
        walk(r, True)
    sky = {e["name"]: e["text"] for e in level if e["parent"] == 0 and e["name"] in SKY}

    kept = []
    for e in menu:
        if e["id"] >= LEVEL_IDS:
            continue
        if e["parent"] == 0 and e["name"] in sky:
            kept.append(sky[e["name"]].replace(f"  - ID: {re.match(r'  - ID: (\d+)', sky[e['name']]).group(1)}", f"  - ID: {e['id']}", 1))
            if e["name"] == SKY[-1]:
                kept += copied
            continue
        kept.append(e["text"])
    if not any(c in kept for c in copied):
        raise SystemExit("menu_backdrop.py: the menu's scene has no Sun to put the backdrop after")
    text = head + "\nEntities:\n" + "\n".join(kept) + "\n"
    with open(sys.argv[2], "w", encoding="utf-8", newline="") as f:
        f.write(text.replace("\n", newline))
    print(f"menu_backdrop.py: {len(copied)} entities of {', '.join(ROOTS)} and the {' and the '.join(SKY)} into {sys.argv[2]}")


main()
