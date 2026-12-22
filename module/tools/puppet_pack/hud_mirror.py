"""Split screen, the second copy of the game's shared screens in the other half (lichii/hook/coop_local_mirror.h): its
pictures and words for the co-op HUD pack (hud.py writes them beside player 2's other HUD pictures). Credit:
ChaoticSPARTAN1 (stream rc2hud-10-b).

Writes (each optional: a missing one is logged and left out; the module then leaves that part of the copy out):
  mirror-saveicon.png        the autosave icon's ring (SaveIcon_00, a white mask)
  mirror-saveicon-sh.png     its shadow (SaveIconSh_00)
  mirror-challenge-band.png  the challenge banner's band (ChallengeAttentionBg_00)
  mirror-timer-band.png      the minigame timer's band (MiniGameTimerBG_00)
  mirror-count-band.png      the minigame count's band (NumBaseMiniGame_00)
  mirror-finish-band.png     the minigame finish band (MiniGameFinishBg_00)
  mirror.json                the game's fixed words from its LayoutMsg text: {"saving": "Saving...", "ready": "Ready...",
                             "go": "Go!", "finished": "Finished!", "cleared": "Cleared!", "record": "New Record!",
                             "slash": "/"}
The words that change at run time (an event's name, the time, a count) are read by the module from the game's own
screen; the font of "Ready... Go!" and "Finished!" is the place card's font-place.otf (place_card.py).

Nothing from the game is in this tool or in git: every picture and word comes from the files given.
"""
import json
import os

from . import texture

# Out name -> the HUD's picture (UI/Layout2Archive/Common...bntx.zs).
TEXTURES = {
    "mirror-saveicon.png": "SaveIcon_00",
    "mirror-saveicon-sh.png": "SaveIconSh_00",
    "mirror-challenge-band.png": "ChallengeAttentionBg_00",
    "mirror-timer-band.png": "MiniGameTimerBG_00",
    "mirror-count-band.png": "NumBaseMiniGame_00",
    "mirror-finish-band.png": "MiniGameFinishBg_00",
}
# mirror.json key -> (the game's text file, its label)
WORDS = {
    "saving": ("LayoutMsg/SaveLoadIcon_00.msbt", "T_Text_00"),
    "ready": ("LayoutMsg/ReadyGo_00.msbt", "L_00-T_Ready_00"),
    "go": ("LayoutMsg/ReadyGo_00.msbt", "L_00-T_Go_00"),
    "finished": ("LayoutMsg/MiniGameFinish_00.msbt", "T_Finish_00"),
    "cleared": ("LayoutMsg/MiniGameFinish_00.msbt", "T_Clear_01"),
    "record": ("LayoutMsg/MiniGameFinish_00.msbt", "T_Good_00"),
    "slash": ("LayoutMsg/NumDisplayMiniGame_00.msbt", "T_Slash_00"),
}
WORDS_OUT = "mirror.json"


def _write(path, data):
    tmp = path + ".tmp"
    with open(tmp, "wb") as f:
        f.write(data)
    os.replace(tmp, path)


def mirror_art(tex, out_dir, log=print):
    """The copies' pictures from `tex` (name -> texture, read from the HUD's pictures). Returns the files made."""
    made = []
    for out_name, name in TEXTURES.items():
        if name in tex:
            t = tex[name]
            _write(os.path.join(out_dir, out_name), texture.png(t.width, t.height, texture.decode(t)))
            made.append(out_name)
    missing = [n for n in TEXTURES if n not in made]
    if missing:
        log(f"co-op HUD: the shared screens' copies have no {', '.join(missing)} (left out)")
    return made


def mirror_words(mals, out_dir, parse_msbt, log=print):
    """mirror.json from the game's text (`mals`: path -> msbt bytes; `parse_msbt`: hud.parse_msbt). Returns how many
    words; none (and no file) when the game has none of them."""
    parsed = {}
    words = {}
    for key, (path, label) in WORDS.items():
        if path not in mals:
            continue
        if path not in parsed:
            parsed[path] = parse_msbt(mals[path])
        word = parsed[path].get(label)
        if word:
            words[key] = word
    missing = [k for k in WORDS if k not in words]
    if missing:
        log(f"co-op HUD: the shared screens' copies have no word for {', '.join(missing)} (left out)")
    if not words:
        return 0
    _write(os.path.join(out_dir, WORDS_OUT), json.dumps(words, ensure_ascii=False, indent=1, sort_keys=True).encode("utf-8"))
    return len(words)
