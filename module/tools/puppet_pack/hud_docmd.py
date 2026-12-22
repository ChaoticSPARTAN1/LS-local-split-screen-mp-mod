"""Split screen, each player's own action button prompt (lichii/hook/coop_local_docommand.h): its pictures and words for
the co-op HUD pack (hud.py writes them beside player 2's other HUD pictures). Credit: ChaoticSPARTAN1 (stream rc2hud-10).

Writes (each optional: a missing one is logged and left out; without them the module leaves the game's prompt as it is):
  docmd-bar.png      the prompt's dark bar (DoCommandBase_00, a white mask the module tints)
  docmd-button.png   the round button under the A letter (DoCommandSubBase_00, a white mask)
  docommand.json     {DoCommand_00 label: the game's word} from LayoutMsg/DoCommand_00.msbt ("Talk": "Talk",
                     "Have": "Pick Up", "Hang": "Climb Down", ...)
The A / B / X / Y letters are the pack's key-a/b/x/y.png already (hud.py P2_TEXTURES).

Nothing from the game is in this tool or in git: every picture and word comes from the files given.
"""
import json
import os

from . import texture

# Out name -> the HUD's picture (UI/Layout2Archive/Common...bntx.zs, read by hud.build with the rest).
TEXTURES = {"docmd-bar.png": "DoCommandBase_00", "docmd-button.png": "DoCommandSubBase_00"}
WORDS = "LayoutMsg/DoCommand_00.msbt"
WORDS_OUT = "docommand.json"


def _write(path, data):
    tmp = path + ".tmp"
    with open(tmp, "wb") as f:
        f.write(data)
    os.replace(tmp, path)


def docmd_art(tex, out_dir, log=print):
    """The prompt's pictures from `tex` (name -> texture, the HUD's pictures hud.build read). Returns the files."""
    made = []
    for out_name, name in TEXTURES.items():
        if name in tex:
            t = tex[name]
            _write(os.path.join(out_dir, out_name), texture.png(t.width, t.height, texture.decode(t)))
            made.append(out_name)
    missing = [n for n in TEXTURES if n not in made]
    if missing:
        log(f"co-op HUD: the action prompt has no {', '.join(missing)} (left out)")
    return made


def docmd_words(mals, out_dir, parse_msbt, log=print):
    """docommand.json from the game's DoCommand_00 text (`mals`: path -> msbt bytes; `parse_msbt`: hud.parse_msbt).
    Only labels with a word (the T_* pane labels are empty). Returns how many words."""
    if WORDS not in mals:
        log(f"co-op HUD: no {WORDS}: no action prompt words (left out)")
        return 0
    words = {k: v for k, v in parse_msbt(mals[WORDS]).items() if v and not k.startswith("T_")}
    _write(os.path.join(out_dir, WORDS_OUT), json.dumps(words, ensure_ascii=False, indent=1, sort_keys=True).encode("utf-8"))
    return len(words)
