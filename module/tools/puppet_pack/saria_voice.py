"""The Saria puppet's own voice: every voice clip Link's SLink user plays gets a Saria clip, made from
Saria's own recorded NPC voice (the English `NV_USen_Custom_Saria_*` clips: her reactions and the
short vocal sounds of her cut scenes; nobody else speaks in them).

How a puppet's voice is chosen (docs/puppet.md, Sound): the actor's ActorInfo `SLinkUserName` (and
its SLink param `UserName`) names an SLink user in `SLink2/slink2.Product.<v>.bslnk`. Each of the
user's call-table entries (the key the animation or the hook plays, e.g. `SwordAttack_M_01`) points
at an asset parameter set whose `RuntimeAssetName` is the clip (`Vo_PlChild_SwordAttack_M_01`).
The clips are looked up in the BARS files that `Sound/ResourceListPack/BarslistPack` lists for that
user name. The other players' Link sounds reach a puppet as those same keys (CoopLinkSound), played on
the puppet's own user.

What this module makes (only additions; the player's own Link and NPC Saria are untouched):
  * two SLink users, copies of `Player_Child` and `Player_Adult` named `CoopSaria_Child` and
    `CoopSaria_Adult`, whose voice entries (GroupName PlayerVoice / DemoActor, a `Vo_Pl*` clip)
    point at new parameter sets naming `Vo_CoopSaria_*` (her girl's voice) and `Vo_CoopSariaA_*`
    (her grown-up voice); every other entry (steps, sword, items, the Ocarina's notes) is the
    player's, byte for byte;
  * `Sound/Resource/CoopSaria_Voice.bars` and `CoopSaria_VoiceAdult.bars` with those clips
    (DSP-ADPCM, kept whole in the BARS);
  * BarslistPack rows for the two users: the player's bars plus the set's BARS;
  * a separate PlayerVoice limiter in Sound/Group, with matching pause and duck behavior.
    Gameplay voice calls use it. DemoActor keeps the original cinematic routing.
  * the size-table rows.
The child Saria actors name `CoopSaria_Child`, the adult copies (CoopSaria_Adult*) `CoopSaria_Adult`
(saria.py); the module wears the adult ones for an adult player (coop_puppet.cpp, DressSaria).

The clips: each of Link's clips is cut into syllables (envelope runs); each syllable gets a piece
of Saria's voice chosen for the same intent (a pool per kind of sound: attack shout, short hup,
pain, strain, breath, calm...) and closeness in length, pitch and voicing, never the same piece
twice in one set of variants. The piece is time-stretched to the syllable and gently re-pitched by
TD-PSOLA (her formants kept, at most a few semitones, following a little of Link's intonation),
its envelope moved toward Link's, set to Link's level and placed at the syllable's time, so the
timing, energy and intent match Link's clip while the voice is hers.
"""
import copy
import os
import re
import struct
import types
import zlib

import numpy as np

from . import voice_dsp as V

USERS = (("CoopSaria_Child", "Player_Child"), ("CoopSaria_Adult", "Player_Adult"))
ACTOR_USER = "CoopSaria_Child"          # the SLink user the child Saria actors name
ADULT_USER = "CoopSaria_Adult"          # ... and the adult ones (CoopSaria_Adult*, saria.py)
BARS_NAME = "CoopSaria_Voice"           # the child set
BARS_PATH = f"Sound/Resource/{BARS_NAME}.bars"
BARS_NAME_ADULT = "CoopSaria_VoiceAdult"   # the adult set
BARS_PATH_ADULT = f"Sound/Resource/{BARS_NAME_ADULT}.bars"
USER_BARS = {"CoopSaria_Child": BARS_NAME, "CoopSaria_Adult": BARS_NAME_ADULT}
RES_PREFIX = "Vo_CoopSaria_"
RES_PREFIX_ADULT = "Vo_CoopSariaA_"
SOURCE_GLOB = "NV_USen_Custom_Saria_"   # Sound/Resource/Stream/<this><clip>.bwav
SLINK_GLOB = "SLink2/slink2.Product.*.bslnk.zs"
BARSLIST_GLOB = "Sound/ResourceListPack/BarslistPack.Product.*.byml.zs"
# Size-table rule of the game's own rows: aligned to 32, plus 584 for a BARS, 264 for these two.
RSTB_EXTRA_BARS = 584
RSTB_EXTRA_DATA = 264
VOICE_GROUPS = ("PlayerVoice", "DemoActor")
GROUP_GLOB = "Sound/Group/GroupSetting.Product.*.byml.zs"
SARIA_GROUP = "CoopSariaVoice"
TOOL_VERSION = 2
# A folder of finished clips (<Saria clip name>.wav: mono 16-bit PCM, 48 kHz) that replace the spliced
# ones of the same name, e.g. the AI-converted screams of saria-voice/tools/ai (made on this machine,
# for this install only). Unset or empty: the spliced clips only.
CLIPS_ENV = "COOP_SARIA_VOICE_CLIPS"
# With it, a picks file (TSV: <Saria clip name> <tab> ai|stock, from saria-voice/review/ai-vs-stock.html):
# only the clips picked "ai" come from the folder, every other clip stays the made (stock) one.
PICKS_ENV = "COOP_SARIA_VOICE_PICKS"
# Without the two variables: this machine's own folder, if it is there (clips/ and picks.tsv; filled by
# saria-voice/tools/ai/install_picks.py). Other machines have none: the made clips only.
LOCAL_PACK = os.path.join(os.path.expanduser("~"), ".local", "share", "saria-vc", "pack")


def ai_sources():
    """(clips folder or None, picks file or None) from the variables, else LOCAL_PACK."""
    clips, picks = os.environ.get(CLIPS_ENV), os.environ.get(PICKS_ENV)
    if not clips and not picks and os.path.isdir(os.path.join(LOCAL_PACK, "clips")):
        clips = os.path.join(LOCAL_PACK, "clips")
        p = os.path.join(LOCAL_PACK, "picks.tsv")
        picks = p if os.path.isfile(p) else None
    return clips, picks


def read_picks(path):
    """{clip name: "ai"|"stock"} of a picks TSV (a header line and # comments allowed)."""
    picks = {}
    with open(path, encoding="utf-8") as f:
        for line in f:
            parts = line.rstrip("\n").split("\t")
            if len(parts) >= 2 and not line.startswith("#") and parts[1].strip() in ("ai", "stock"):
                picks[parts[0].strip()] = parts[1].strip()
    return picks


class VoiceError(RuntimeError):
    pass


# ============================================================================ Saria's pieces
# (clip, start s, end s): the voiced or breathed part of one of her clips (syllables found by the
# envelope, saria-voice/tools/syllables.py), grouped by what they can stand for.

STRONG = [  # shouts: attacks, big jumps, spells
    ("SurpriseL00", 0.02, 0.53), ("SurpriseL01", 0.01, 0.29), ("SurpriseM01", 0.01, 0.27),
    ("SurpriseM00", 0.03, 0.22), ("CallFar00", 0.03, 0.77), ("CallFar01", 0.03, 0.67),
    ("Notice01", 0.00, 0.22), ("SurpriseS00", 0.03, 0.24),
]
# light calls (her greetings): throws and waves only, not attacks (they may be a word)
CALLS = [("Greeting00", 0.03, 0.39), ("Greeting01", 0.03, 0.37)]
SHORT = [  # one quick syllable: hup, ha
    ("LaughL00", 0.16, 0.26), ("LaughL00", 0.32, 0.38), ("LaughL00", 0.48, 0.56),
    ("LaughS00", 0.32, 0.39), ("LaughS01", 0.18, 0.31),
    ("Dm_MelodyGet_Saria_0003_Sp00", 0.19, 0.28), ("Dm_MelodyGet_Saria_0003_Sp00", 0.33, 0.40),
    ("Dm_MelodyGet_Saria_0003_Sp00", 0.47, 0.53), ("Dm_MelodyGet_Saria_0002_Sp00", 0.14, 0.28),
    ("Dm_Kokiri_0060_0010_Sp00", 0.16, 0.23), ("Dm_Kokiri_0060_0010_Sp00", 0.26, 0.35),
    ("SurpriseL01", 0.01, 0.13), ("Notice01", 0.00, 0.12), ("SurpriseM01", 0.01, 0.13),
]
PAIN = [
    ("Painful00", 0.04, 0.42), ("Painful01", 0.01, 0.22), ("Angry00", 0.04, 0.31),
    ("SurpriseM00", 0.03, 0.22), ("SurpriseS01", 0.02, 0.17), ("Angry01", 0.07, 0.64),
    ("SurpriseL01", 0.01, 0.29), ("Painful00", 0.04, 0.30),
]
STRAIN = [  # effort held: push, lift, charge, stand up
    ("Angry01", 0.07, 0.64), ("Think00", 0.19, 0.92), ("Think01", 0.05, 0.79),
    ("Dm_Kokiri_0060_0004_Sp00", 0.05, 0.58), ("Dm_MelodyGet_Saria_0001_Sp00", 0.05, 0.45),
    ("Dm_MelodyGet_Saria_0012_Sp00", 0.02, 0.35), ("Angry00", 0.04, 0.31),
    ("Dm_Kokiri_0060_0010_Sp00", 0.03, 0.13), ("Painful01", 0.01, 0.22),
]
SAD = [
    ("Sad00", 0.08, 0.74), ("Sad01", 0.05, 0.48), ("Angry01", 0.07, 0.64),
    ("Dm_MelodyGet_Saria_0008_Sp00", 0.01, 0.76), ("Painful00", 0.04, 0.42),
]
BREATH = [
    ("Dm_Kokiri_0145_0001_Sp00", 0.03, 0.19), ("Dm_Kokiri_0145_0019_Sp00", 0.01, 0.29),
    ("Dm_Kokiri_0060_0008_Sp00", 0.03, 0.45), ("Dm_MelodyGet_Saria_0000_Sp00", 0.04, 0.26),
    ("Dm_Kokiri_0145_0023_Sp00", 0.07, 0.54), ("Dm_Kokiri_0145_0025_Sp00", 0.10, 0.46),
    ("Dm_Kokiri_0145_0031_Sp00", 0.16, 0.63), ("Dm_Kokiri_0145_0032_Sp00", 0.07, 0.43),
    ("Dm_Kokiri_0145_0033_Sp00", 0.10, 0.45), ("Ease00", 0.05, 0.51), ("Ease01", 0.06, 0.36),
    ("Dm_MelodyGet_Saria_0013_Sp00", 0.06, 0.41),
]
GASP = [
    ("SurpriseS01", 0.02, 0.17), ("Dm_Kokiri_0145_0019_Sp00", 0.01, 0.29),
    ("Dm_MelodyGet_Saria_0000_Sp00", 0.04, 0.26), ("Notice00", 0.05, 0.25), ("SurpriseS00", 0.03, 0.24),
]
CALM = [  # idle: hm, mm, sighs, little hums
    ("Think00", 0.19, 0.92), ("Think01", 0.05, 0.79), ("TalkPositive00", 0.01, 0.35),
    ("TalkPositive01", 0.00, 0.28), ("TalkPositive02", 0.01, 0.94), ("QuestionNormal00", 0.05, 0.40),
    ("Ease00", 0.05, 0.51), ("Ease01", 0.06, 0.36), ("Happy00", 0.03, 0.75),
    ("Dm_MelodyGet_Saria_0004_Sp00", 0.01, 0.41), ("Dm_MelodyGet_Saria_0006_Sp00", 0.03, 0.42),
    ("Dm_MelodyGet_Saria_0010_Sp00", 0.01, 0.40), ("Dm_Kokiri_0060_0006_Sp00", 0.02, 0.32),
    ("Notice00", 0.05, 0.25),
]
HAPPY = [
    ("Happy00", 0.03, 0.75), ("Happy01", 0.04, 0.71), ("LaughL01", 0.02, 0.49),
    ("LaughS00", 0.10, 0.39), ("Ease00", 0.05, 0.51), ("Ease01", 0.06, 0.36),
]
QUESTION = [("QuestionNormal00", 0.05, 0.40), ("Notice00", 0.05, 0.25), ("TalkPositive01", 0.00, 0.28),
            ("Dm_MelodyGet_Saria_0012_Sp00", 0.02, 0.35)]
SCREAM = [("CallFar00", 0.03, 0.77), ("SurpriseL00", 0.02, 0.53), ("CallFar01", 0.03, 0.67)]
# Her held open-vowel cries (F1 850-1200 Hz, F2 1750-2200 Hz: the same "ah" colour), chained for long screams.
SCREAM_CHAIN = [("SurpriseL00", 0.02, 0.53), ("CallFar00", 0.03, 0.77), ("CallFar01", 0.03, 0.67),
                ("SurpriseL01", 0.01, 0.29), ("SurpriseM01", 0.01, 0.27)]

# Kinds of Link's clips (by the name without "Vo_PlChild_" and the variant number), first match wins:
# (pattern, pool, settings). env: how far the envelope follows Link's; contour: how much of Link's
# intonation is followed; stretch: the most a piece is lengthened; gain: dB over Link's level;
# eq: extra equaliser bands; vib: vibrato depth in semitones for long held sounds.
KINDS = [
    (r"FallingScream|WallMasterReturn_Scream", SCREAM, dict(env=1.0, contour=0.5, stretch=1.4, chain=True, phrase=4.0)),
    (r"LavaSwallowedDamage|LavaDamage|AntlionDamage", SCREAM + PAIN[:1], dict(env=0.9, contour=0.4, stretch=1.4, chain=True, phrase=2.5)),
    (r"RotaryCut_B|_Shoot|Shoot_", STRONG[:7], dict(env=0.75, contour=0.4, stretch=2.0)),
    (r"SwordAttack_B|JumpAttack|RotaryCut_S|Hammer|HorseSpurs_B", STRONG, dict(env=0.8, contour=0.35, stretch=1.9)),
    (r"ThrowingBom|Throw|Boomerang_", STRONG + CALLS, dict(env=0.8, contour=0.3)),
    (r"SwordAttack_M|Jump_B|FallSuddenly|GrabFall|Shield_B|Diving|HookShot|NormalBlock|SilverGlove_Throw|JumpCliffs|HorseJumpoff", STRONG, dict(env=0.8, contour=0.3)),
    (r"SwordAttack_S|Jump_S|SideStep|BackFlip|RollAttack_|Swing|WaveArms|ReachingTop|lifting_|ThrowingNuts|ClimbJump|HorseSpurs_S|GrabJump|HorseRide|HorseGetoff",
     SHORT, dict(env=0.85, contour=0.25)),
    (r"Shield_S|BoomerangC|CrawlingPosition|CrawlingForward|ClimbSt", SHORT + STRAIN[-2:], dict(env=0.8, contour=0.2)),
    (r"RollAttackDamage|Damage_S|FireDamage_S|IceDamage|Damage_M|FireDamage_L|ElectricDamage_S", PAIN, dict(env=0.8, contour=0.35)),
    (r"Damage_B", PAIN[:1] + STRONG[:2] + PAIN[5:6], dict(env=0.75, contour=0.4, stretch=2.0)),
    (r"ElectricDamage_L", PAIN + SAD[:1], dict(env=0.7, contour=0.4, stretch=2.2, trem=16.0)),
    (r"PoisonDamage|DrinkDamage|WaterDeath|Death|StickBurnsOut|LandingDamage", SAD + PAIN[:3], dict(env=0.7, contour=0.4, stretch=2.0)),
    (r"WaterInBubble", PAIN + BREATH[:4], dict(env=0.7, contour=0.3, stretch=1.8,
                                                 eq=[("lp", 1800.0, 0, 0), ("lowshelf", 400.0, 3.0, 1.0)])),
    (r"liftingImpossible|Push|StandDesperately|DyingStandup|RC_Store|_Charge|Charge_|Climb_|Flail|Plug|Squat|Sword_O|Return|TresureBox_B|TreasureBox_|OpenBox|BoxClimb|SilverGlove_LiftUp|Shoes",
     STRAIN, dict(env=0.7, contour=0.3, stretch=2.2)),
    (r"HeavyBbreathing|SleepingBreath|EscapedBreath|DrinkBreath|BottleDrink_|Drink_|Emerge|Release|StandUp|CrawlingForward", BREATH,
     dict(env=0.6, contour=0.2, stretch=2.0)),
    (r"Surprised|WakeUp", GASP + QUESTION[:1], dict(env=0.6, contour=0.3)),
    (r"Nod|ZeroBullet|ZeroTool|ZeroMasterSword", QUESTION + CALM[2:4], dict(env=0.6, contour=0.3)),
    (r"BottleDrinkEd|DrinkEnd|Satisfaction|Stretching", HAPPY, dict(env=0.6, contour=0.3, stretch=2.0)),
    (r"Wait|SlidingSlope|Npc_Dream|Dm_|TimeTemple", CALM + HAPPY[:3], dict(env=0.6, contour=0.3, stretch=2.0)),
]
DEFAULT_KIND = (CALM, dict(env=0.6, contour=0.3, stretch=2.0))

# A syllable that is mostly breath takes a breath piece whatever its kind (unvoiced share).
BREATHY = 0.3


def kind_of(stem):
    for pat, pool, opts in KINDS:
        if re.search(pat, stem):
            return pat, pool, opts
    return "default", DEFAULT_KIND[0], DEFAULT_KIND[1]


def clip_stem(res):
    """'Vo_PlChild_SwordAttack_M_01' -> 'SwordAttack_M_01' (any Vo_Pl<Age>_ prefix)."""
    return re.sub(r"^Vo_Pl[A-Za-z]+_", "", res)


def saria_res(link_res, adult=False):
    return (RES_PREFIX_ADULT if adult else RES_PREFIX) + clip_stem(link_res)


# ============================================================================ the SLink file


class Slink:
    """Just enough of xlink2's resource (XLNK version 0x22) to copy a user with new voice clips.

    Layout: header 0x60 (positions are absolute, u64: trigger-overwrite table 0x18, local
    properties 0x20, ex region 0x40, condition table 0x50, name table 0x58; counts: params 0x0C,
    asset params 0x10, users 0x48); u32 CRC32 per user (sorted); u64 offset per user; the param
    define table (its size first); the asset parameter sets (u64 mask, one u32 per set bit: type in
    the top byte, a name-table offset for strings); the rest of the common tables; the users;
    the conditions; the name table. A user's call-table entries (0x30 bytes) hold their parameter
    set's position from the start of the asset parameter table at +0x20 (u64).
    """

    def __init__(self, data):
        d = self.d = bytes(data)
        if d[:4] != b"XLNK" or struct.unpack_from("<I", d, 8)[0] != 0x22:
            raise VoiceError("the SLink file is not the XLNK version 0x22 this tool reads")
        self.n_param, self.n_aparam = struct.unpack_from("<II", d, 0x0C)
        self.trig_pos, self.lprop_pos = struct.unpack_from("<QQ", d, 0x18)
        self.ex_pos, = struct.unpack_from("<Q", d, 0x40)
        self.n_user, = struct.unpack_from("<I", d, 0x48)
        self.cond_pos, self.name_pos = struct.unpack_from("<QQ", d, 0x50)
        n = self.n_user
        self.hashes = list(struct.unpack_from(f"<{n}I", d, 0x60))
        self.offs = list(struct.unpack_from(f"<{n}Q", d, 0x60 + 4 * n))
        self.pdt = 0x60 + 12 * n
        size, nu, na, _x, nt = struct.unpack_from("<5I", d, self.pdt)
        self.n_user_params = nu
        self.ap_table = self.pdt + size
        ents = self.pdt + 0x18
        strbase = ents + 24 * (nu + na + nt)
        self.ap_names = []
        for i in range(nu, nu + na):
            np_, = struct.unpack_from("<Q", d, ents + 24 * i)
            self.ap_names.append(self._cstr(strbase + np_))
        # the asset parameter table must end where the trigger-overwrite table starts
        p = self.ap_table
        total = 0
        for _ in range(self.n_aparam):
            k = bin(struct.unpack_from("<Q", d, p)[0]).count("1")
            total += k
            p += 8 + 4 * k
        if p != self.trig_pos or total != self.n_param:
            raise VoiceError("the SLink file's asset parameter table is not laid out as expected")
        self.ap_end = p

    def _cstr(self, p):
        return self.d[p:self.d.index(b"\0", p)].decode("utf-8", "replace")

    def name(self, off):
        return self._cstr(self.name_pos + off)

    def user_span(self, user):
        h = zlib.crc32(user.encode())
        if h not in self.hashes:
            raise VoiceError(f"the SLink file has no user {user}")
        o = self.offs[self.hashes.index(h)]
        later = [x for x in self.offs if x > o]
        return o, (min(later) if later else self.cond_pos)

    def param_set(self, pos):
        """(bytes, {name: (type, value)}) of the asset parameter set at table + pos."""
        p = self.ap_table + pos
        if not (self.ap_table <= p < self.ap_end):
            return None, {}
        mask, = struct.unpack_from("<Q", self.d, p)
        out, k = {}, 0
        for bit in range(64):
            if mask >> bit & 1:
                v, = struct.unpack_from("<I", self.d, p + 8 + 4 * k)
                name = self.ap_names[bit] if bit < len(self.ap_names) else f"bit{bit}"
                out[name] = (v >> 24, v & 0xFFFFFF, k)
                k += 1
        return self.d[p:p + 8 + 4 * k], out

    def calls(self, user):
        """[(absolute position of the entry, key, parameter set position)] of a user's call table."""
        o, _ = self.user_span(user)
        h = struct.unpack_from("<IHHI", self.d, o)
        n_local, n_call = h[1], h[3]
        start = (0x38 + 8 * n_local + 4 * self.n_user_params + 2 * n_call + 3) & ~3   # (4-byte aligned)
        out = []
        for k in range(n_call):
            p = o + start + 0x30 * k
            key_off, = struct.unpack_from("<Q", self.d, p)
            ppos, = struct.unpack_from("<Q", self.d, p + 0x20)
            out.append((p, self.name(key_off), ppos))
        return out

    def voice_calls(self, user):
        """[(entry position, key, Link's clip name, parameter bytes, string params)] of the voice entries."""
        out = []
        for p, key, ppos in self.calls(user):
            raw, ps = self.param_set(ppos)
            if not raw or "RuntimeAssetName" not in ps or "GroupName" not in ps:
                continue
            t, v, _ = ps["RuntimeAssetName"]
            tg, vg, _ = ps["GroupName"]
            if t != 1 or tg != 1 or self.name(vg) not in VOICE_GROUPS:
                continue
            res = self.name(v)
            if not res.startswith("Vo_Pl"):
                continue
            out.append((p, key, res, raw, ps))
        return out


def patch_slink(data, retarget):
    """New SLink bytes with the users of USERS added. `retarget[(new user, Link's clip)]` is the
    clip name the copy plays instead. Returns (bytes, report)."""
    s = Slink(data)
    d = s.d
    for new, _ in USERS:
        if zlib.crc32(new.encode()) in s.hashes:
            raise VoiceError(f"the SLink file already has a user {new}")
    # new strings, appended to the name table
    strings = {}
    name_size = len(d) - s.name_pos
    blob = bytearray()

    def string(text):
        if text not in strings:
            strings[text] = name_size + len(blob)
            blob.extend(text.encode() + b"\0")
        return strings[text]

    # new parameter sets, appended to the asset parameter table; their positions are table-relative
    sets = bytearray()
    set_pos = {}
    n_params = 0
    base_rel = s.ap_end - s.ap_table

    def param_set(raw, ps, clip):
        nonlocal n_params
        b = bytearray(raw)
        _t, _v, k = ps["RuntimeAssetName"]
        struct.pack_into("<I", b, 8 + 4 * k, (1 << 24) | string(clip))
        # PlayerVoice uses a global one-voice, latest-wins limiter. Give
        # the puppet its own instance. Cinematic DemoActor stays shared.
        _, group, k = ps["GroupName"]
        if s.name(group) == "PlayerVoice":
            struct.pack_into("<I", b, 8 + 4 * k, (1 << 24) | string(SARIA_GROUP))
        b = bytes(b)
        if b not in set_pos:
            set_pos[b] = base_rel + len(sets)
            sets.extend(b)
            n_params += (len(b) - 8) // 4
        return set_pos[b]

    blocks = []
    report = {}
    for new, src in USERS:
        o, e = s.user_span(src)
        blk = bytearray(d[o:e])
        if len(blk) % 8:
            raise VoiceError(f"user {src} is not 8-byte sized")
        done = 0
        for p, key, res, raw, ps in s.voice_calls(src):
            clip = retarget.get((new, res))
            if not clip:
                continue
            struct.pack_into("<Q", blk, p - o + 0x20, param_set(raw, ps, clip))
            done += 1
        report[new] = done
        blocks.append((new, bytes(blk)))
    n_sets = len(set_pos)
    if len(sets) % 8:  # keep every later table where its alignment was: one more (unused) copy
        for raw in list(set_pos):
            if len(raw) % 8 == 4:
                sets.extend(raw)
                n_params += (len(raw) - 8) // 4
                n_sets += 1
                break
        else:
            raise VoiceError("cannot keep the SLink tables aligned")
    if len(blocks) * 12 % 8:
        raise VoiceError("an even number of users keeps the tables aligned")

    d1 = 12 * len(blocks)               # the hash and offset rows
    d2 = len(sets)                      # the new parameter sets
    users_end = s.cond_pos              # the users run up to the condition table
    d3 = sum(len(b) for _, b in blocks)

    head = bytearray(d[:0x60])
    rows = [(h, off + d1 + d2) for h, off in zip(s.hashes, s.offs)]
    pos = users_end + d1 + d2
    for new, b in blocks:
        rows.append((zlib.crc32(new.encode()), pos))
        pos += len(b)
    rows.sort()
    n = len(rows)
    tables = struct.pack(f"<{n}I", *[h for h, _ in rows]) + struct.pack(f"<{n}Q", *[q for _, q in rows])
    body = d[s.pdt:s.ap_end] + bytes(sets) + d[s.ap_end:users_end] + b"".join(b for _, b in blocks) \
        + d[users_end:] + bytes(blob)
    out = bytearray(head + tables + body)
    out.extend(b"\0" * (-len(out) % 8))
    struct.pack_into("<I", out, 4, len(out))
    struct.pack_into("<II", out, 0x0C, s.n_param + n_params, s.n_aparam + n_sets)
    struct.pack_into("<QQ", out, 0x18, s.trig_pos + d1 + d2, s.lprop_pos + d1 + d2)
    struct.pack_into("<Q", out, 0x40, s.ex_pos + d1 + d2)
    struct.pack_into("<I", out, 0x48, n)
    struct.pack_into("<QQ", out, 0x50, s.cond_pos + d1 + d2 + d3, s.name_pos + d1 + d2 + d3)
    out = bytes(out)
    check_slink(d, out, retarget)
    report.update(sets=n_sets, strings=len(strings), grew=len(out) - len(d))
    return out, report


def check_slink(old, new, retarget):
    """Reads the patched file back: same tables, every old user byte-identical, the copies' voice
    entries naming the new clips and every other entry the player's."""
    a, b = Slink(old), Slink(new)
    if b.n_user != a.n_user + len(USERS):
        raise VoiceError("check: user count")
    for h, o in zip(a.hashes, a.offs):
        o2 = b.offs[b.hashes.index(h)]
        e = min([x for x in a.offs if x > o] or [a.cond_pos])
        if a.d[o:e] != b.d[o2:o2 + (e - o)]:
            raise VoiceError("check: an old user changed")
    if a.d[a.cond_pos:] != b.d[b.cond_pos:b.cond_pos + len(a.d) - a.cond_pos]:
        raise VoiceError("check: the condition or name table changed")
    first_a, first_b = min(a.offs), min(b.offs)
    if a.d[a.pdt:a.ap_end] != b.d[b.pdt:b.pdt + (a.ap_end - a.pdt)] or \
            a.d[a.trig_pos:first_a] != b.d[b.trig_pos:first_b]:
        raise VoiceError("check: the common tables changed")
    for new, src in USERS:
        ca, cb = a.calls(src), b.calls(new)
        if len(ca) != len(cb):
            raise VoiceError("check: call table length")
        for (pa, ka, qa), (pb, kb, qb) in zip(ca, cb):
            if ka != kb:
                raise VoiceError("check: keys")
            ra, psa = a.param_set(qa)
            rb, psb = b.param_set(qb)
            if qa == qb:
                if ra != rb:
                    raise VoiceError("check: a kept entry changed")
                continue
            clip_b = b.name(psb["RuntimeAssetName"][1])
            clip_a = a.name(psa["RuntimeAssetName"][1])
            if retarget.get((new, clip_a)) != clip_b:
                raise VoiceError(f"check: {new} {ka} plays {clip_b}")
            expected = a.name(psa["GroupName"][1])
            if expected == "PlayerVoice":
                expected = SARIA_GROUP
            if b.name(psb["GroupName"][1]) != expected:
                raise VoiceError("check: wrong voice group")
            for k, v in psa.items():
                if k not in ("RuntimeAssetName", "GroupName") and psb.get(k) != v:
                    raise VoiceError("check: a voice entry's other params changed")


# ============================================================================ BarslistPack (big-endian BYML)


def byml_be():
    """puppet_pack.byml read and written big-endian (`BY`, as the BarslistPack is): the same code
    with the byte order swapped."""
    here = os.path.join(os.path.dirname(os.path.abspath(__file__)), "byml.py")
    with open(here, encoding="utf-8") as f:
        src = f.read()
    src = src.replace('"<', '">').replace('"little"', '"big"').replace('b"YB"', 'b"BY"')
    mod = types.ModuleType("puppet_pack.byml_be")
    exec(compile(src, "byml_be", "exec"), mod.__dict__)
    return mod


def add_voice_group(doc):
    """Give Saria a separate one-voice slot with the same routing and ducking."""
    params = doc["GroupParam"]
    if SARIA_GROUP in params:
        raise VoiceError("the sound table already has a Saria group")
    world, = [row["World"] for row in doc["GroupTree"]["Root"] if "World" in row]
    players, = [row["PlayerFolder"] for row in world if "PlayerFolder" in row]
    if players.count({"PlayerVoice": []}) != 1:
        raise VoiceError("expected one PlayerVoice group")
    params[SARIA_GROUP] = copy.deepcopy(params["PlayerVoice"])
    players.append({SARIA_GROUP: []})
    for rule in doc["ManualDucking"].values():
        targets = rule.get("Targets", [])
        targets.extend([dict(row, TargetGroupName=SARIA_GROUP) for row in targets
                        if row.get("TargetGroupName") == "PlayerVoice"])


def patch_groups(data):
    codec = byml_be()
    doc = codec.loads(data)
    add_voice_group(doc)
    out = codec.dumps(doc)
    if codec.loads(out) != doc:
        raise VoiceError("check: invalid Saria voice group table")
    return out


def patch_barslist(data):
    B = byml_be()
    doc = B.loads(data)
    table = doc["BarslistTable"]
    for new, src in USERS:
        if src not in table:
            raise VoiceError(f"the BarslistPack has no {src}")
        row = {k: list(v) if isinstance(v, list) else v for k, v in table[src].items()}
        row["Bars"] = list(row.get("Bars", [])) + [f"{USER_BARS[new]}.bars"]
        table[new] = row
    doc["BarslistTable"] = dict(sorted(table.items(), key=lambda kv: kv[0].encode()))
    large = doc.get("LargeBars")
    if isinstance(large, dict):
        for b in USER_BARS.values():
            large.setdefault(f"{b}.bars", 0)
        doc["LargeBars"] = dict(sorted(large.items(), key=lambda kv: kv[0].encode()))
    out = B.dumps(doc)
    back = B.loads(out)["BarslistTable"]
    for new, src in USERS:
        if back[new]["Bars"][-1] != f"{USER_BARS[new]}.bars":
            raise VoiceError("check: BarslistPack row")
    return out


# ============================================================================ making the clips


# The grown-up Saria (about twenty): her own pieces, pitched down (her register less 3 semitones, the
# part above 240 Hz squeezed, 30 % of the way to adult Link's; 2 to 8 semitones in all), formants 9 % lower (a longer vocal
# tract), less of Link's intonation and vibrato, a little less air on the highs.
ADULT_FORMANT = 0.91
ADULT_CONTOUR = 0.6
ADULT_EQ = [("highshelf", 6000.0, -3.0, 1.0), ("lowshelf", 300.0, 1.5, 1.0)]


def adult_ratio(smed, lmed):
    """The pitch ratio for a piece of median smed against adult Link's median lmed (Hz)."""
    if not smed:
        return 2 ** (-3 / 12)
    h = smed * 2 ** (-3 / 12)
    if h > 240.0:
        h = 240.0 * (h / 240.0) ** 0.6
    if lmed:
        h = h ** 0.7 * lmed ** 0.3
    h = max(h, 175.0)
    return float(np.clip(h / smed, 2 ** (-8 / 12), 2 ** (-2 / 12)))


class Source:
    """One of Saria's clips with its F0 track and pitch marks (made once)."""

    def __init__(self, x):
        self.x = np.asarray(x, np.float64)
        self.f0 = V.smooth_f0(V.f0_track(self.x))
        self.marks, self.periods, self.voiced = V.pitch_marks(self.x, self.f0)


def syllables(x, rel_db=-28.0, dip_db=8.0, min_len=0.03, sr=V.RATE):
    """[(start, end)] samples of the envelope runs within rel_db of the peak, split at dips."""
    e = V.rms_env(x, sr, 0.012)
    db = 20 * np.log10(e / e.max())
    on = db > rel_db
    runs, i, n = [], 0, len(x)
    while i < n:
        if on[i]:
            j = i
            while j < n and on[j]:
                j += 1
            runs.append((i, j))
            i = j
        else:
            i += 1
    res = []
    for a, b in runs:
        cut = [a]
        for p in range(a + 240, b - 240, 240):
            lo, hi = max(a, p - 4800), min(b, p + 4800)
            if db[p] < min(db[lo:p].max(), db[p:hi].max()) - dip_db and db[p] <= db[max(a, p - 480):min(b, p + 480)].min():
                if p - cut[-1] > min_len * sr:
                    cut.append(p)
        cut.append(b)
        for u, v in zip(cut[:-1], cut[1:]):
            if v - u >= min_len * sr:
                res.append((u, v))
            elif res:
                res[-1] = (res[-1][0], v)
    return res


def phrases(sylls, longest=1.0, gap=0.12, sr=V.RATE):
    """Syllables closer than `gap` joined (up to `longest` seconds): one piece of her voice covers
    a run of Link's syllables, so a clip is never a patchwork of many different sounds."""
    out = []
    for a, b in sylls:
        if out and a - out[-1][1] < gap * sr and b - out[-1][0] <= longest * sr:
            out[-1] = (out[-1][0], b)
        else:
            out.append((a, b))
    return out


def seg_stats(src, a, b):
    f = src.f0[a:b]
    v = f[f > 0]
    return dict(dur=(b - a) / V.RATE, f0=float(np.median(v)) if len(v) else 0.0, voiced=len(v) / max(1, b - a))


class Maker:
    """Makes the Saria clips from Saria's source clips and Link's reference clips."""

    def __init__(self, sources):
        self.src = {k: Source(x) for k, x in sources.items()}
        self.used = {}
        self.log = []

    def pick(self, pool, need, avoid):
        """The piece of `pool` closest to the syllable `need` (dur, f0, voiced)."""
        best, bc = None, None
        for seg in pool:
            clip, t0, t1 = seg
            if clip not in self.src:
                continue
            s = self.src[clip]
            a, b = int(t0 * V.RATE), min(len(s.x), int(t1 * V.RATE))
            st = seg_stats(s, a, b)
            c = abs(np.log(max(st["dur"], 0.02) / max(need["dur"], 0.02))) * 0.8
            if need["dur"] / max(st["dur"], 1e-3) > need["stretch"]:
                c += 2.0
            if st["f0"] and need["f0"]:
                c += abs(np.log2(st["f0"] / need["f0"])) * 1.2
            c += abs(st["voiced"] - need["voiced"]) * 2.0
            c += 0.35 * self.used.get(seg, 0)
            if seg in avoid:
                c += 3.0
            if bc is None or c < bc:
                best, bc = seg, c
        return best

    def make(self, stem, link, variant_used, adult=False):
        """Saria's clip for Link's clip `link` (float, RATE). `variant_used`: pieces already used by
        the other variants of this sound. `adult`: the grown-up Saria (render: lower voice, longer
        vocal tract, calmer), against adult Link's clip."""
        pat, pool, opts = kind_of(stem)
        link = np.asarray(link, np.float64)
        n = len(link)
        lf0 = V.smooth_f0(V.f0_track(link))
        lenv = V.rms_env(link, V.RATE, 0.010)
        out = np.zeros(n + V.RATE)
        rng = np.random.default_rng(zlib.crc32(stem.encode()))
        sylls = phrases(syllables(link), opts.get("phrase", 1.0))
        used_here = []
        for (a, b) in sylls:
            f = lf0[a:b]
            vv = f[f > 0]
            need = dict(dur=(b - a) / V.RATE, f0=float(np.median(vv)) if len(vv) else 0.0,
                        voiced=len(vv) / max(1, b - a), stretch=opts.get("stretch", 1.9))
            ppool = BREATH if need["voiced"] < BREATHY and pool is not BREATH and need["dur"] > 0.05 else pool
            seg = self.pick(ppool, need, set(variant_used) | set(used_here))
            if seg is None:
                continue
            used_here.append(seg)
            self.used[seg] = self.used.get(seg, 0) + 1
            if opts.get("chain") and need["dur"] > 0.6:
                y = self.chain(seg, need, lf0[a:b], opts, rng, adult)
            else:
                y = self.render(seg, need, lf0[a:b], opts, rng, adult)
            # envelope toward Link's syllable, level to Link's
            m = len(y)
            tenv = lenv[a:a + m] if a + m <= n else np.concatenate([lenv[a:n], np.full(a + m - n, 1e-6)])
            y = V.env_transfer(y, tenv, opts.get("env", 0.6))
            lv = np.percentile(lenv[a:b], 95)
            yv = np.percentile(V.rms_env(y, V.RATE, 0.010), 95)
            if yv > 1e-9:
                y *= lv / yv * 10 ** (opts.get("gain", 0.0) / 20)
            y = V.fade(y, 0.004, 0.012)
            out[a:a + m] += y
            self.log.append((("A:" if adult else "") + stem, seg, round(need["dur"], 3), round(m / V.RATE, 3)))
        if opts.get("eq"):
            out = V.fft_eq(out, opts["eq"])
        out = V.fft_eq(out, [("hp", 90.0, 0, 0)])
        if adult:   # a little less air on the highs, a little more chest
            out = V.fft_eq(out, ADULT_EQ)
        pk = np.abs(out).max()
        lim = min(0.89, np.abs(link).max() * 1.4 + 1e-6)
        if pk > lim:
            out *= lim / pk
        # keep Link's lead-in (the timing), drop the silent tail
        e = V.rms_env(out, V.RATE, 0.005)
        live = np.where(e > max(e.max(), 1e-9) * 10 ** (-60 / 20))[0]
        end = min(len(out), (live[-1] + int(0.02 * V.RATE)) if len(live) else n)
        return out[:max(end, int(0.05 * V.RATE))].astype(np.float32), used_here

    def chain(self, first, need, lf0, opts, rng, adult):
        """A long held cry (a falling scream): several of her own held cries one after another, each
        only gently stretched (at most 1.4), all set to one pitch line (her register met with Link's,
        following his slow fall), joined by 90 ms equal-power crossfades: the first keeps its attack,
        the last its release, the ones between only their steady middle. No vibrato, no long stretch."""
        total = int(need["dur"] * V.RATE)
        xf = int(0.09 * V.RATE)
        order = [first] + [p for p in SCREAM_CHAIN if p != first]
        ff = self.src[first[0]].f0[int(first[1] * V.RATE):int(first[2] * V.RATE)]
        fmed = float(np.median(ff[ff > 0])) if (ff > 0).any() else 600.0
        lv = lf0[lf0 > 0]
        lmed = float(np.median(lv)) if len(lv) else fmed
        target = (lmed * fmed) ** 0.5
        if adult:
            target = fmed * adult_ratio(fmed, lmed)
        target = float(np.clip(target, 420.0 if adult else 520.0, 700.0 if adult else 820.0))
        # one pitch line through every piece: most of each piece's own movement replaced by Link's slow fall
        sub = dict(opts, vib=0.0, contour=0.85, cmax=4.0)
        out = np.zeros(total + V.RATE)
        pos, i = 0, 0
        while pos < total - xf and i < 12:
            clip, t0, t1 = order[i % len(order)]
            L = t1 - t0
            rest = (total - pos) / V.RATE
            last = rest <= (L * (0.7 if i else 1.0)) * sub["stretch"] + 0.09
            a0 = t0 + (0.3 * L if i else 0.0)
            a1 = t1 if last else t0 + 0.85 * L
            dur = min(rest if last else (a1 - a0) * min(1.3, sub["stretch"]), rest)
            seg = (clip, a0, a1)
            q0 = pos
            y = self.render(seg, dict(need, dur=dur), lf0[q0:q0 + int(dur * V.RATE)], sub, rng, adult, target=target)
            if i:
                y[:xf] *= np.sin(np.linspace(0, np.pi / 2, min(xf, len(y))))[:len(y[:xf])]
            if not last and len(y) > xf:
                y[-xf:] *= np.cos(np.linspace(0, np.pi / 2, xf))
            out[pos:pos + len(y)] += y
            pos += max(len(y) - xf, int(0.05 * V.RATE))
            self.log.append(("  chain", seg, round(dur, 3), round(len(y) / V.RATE, 3)))
            i += 1
            if last:
                break
        return out[:max(pos + xf, 1)][:total + xf]

    def render(self, seg, need, lf0, opts, rng, adult=False, target=None):
        """The piece `seg` fitted to the syllable: stretched to its length (within limits; cut with a
        fade if still longer), re-pitched toward it by at most 3 semitones plus a little of Link's
        intonation (outliers dropped, smoothed over 40 ms, at most 2.5 semitones either way)."""
        clip, t0, t1 = seg
        s = self.src[clip]
        a, b = int(t0 * V.RATE), min(len(s.x), int(t1 * V.RATE))
        L = b - a
        want = int(need["dur"] * V.RATE)
        k = float(np.clip(want / L, 0.6, opts.get("stretch", 1.9)))
        out_len = int(L * k)
        sf = s.f0[a:b]
        sv = sf[sf > 0]
        smed = float(np.median(sv)) if len(sv) else 0.0
        lf = np.array(lf0, np.float64)
        lv = lf[lf > 0]
        lmed = float(np.median(lv)) if len(lv) else 0.0
        if lmed:   # Link's octave slips out
            lf[(lf > 0) & (np.abs(np.log2(np.maximum(lf, 1) / lmed)) > 0.6)] = 0
        if target and smed:
            base = float(np.clip(target / smed, 2 ** (-6 / 12), 2 ** (6 / 12)))
        elif adult:
            base = adult_ratio(smed, lmed)
        else:
            base = float(np.clip((lmed / smed) ** 0.5, 2 ** (-3 / 12), 2 ** (3 / 12))) if smed and lmed else 1.0
            base *= 2 ** (opts.get("pitch", 0.0) / 12)
            if smed and smed * base < 220.0:   # never below her own speaking range
                base = max(base, min(1.0, 220.0 / smed))
        c = opts.get("contour", 0.3) * (ADULT_CONTOUR if adult else 1.0)
        vib = opts.get("vib", 0.0) * (ADULT_CONTOUR if adult else 1.0)
        trem = opts.get("trem", 0.0)
        phase = rng.uniform(0, 2 * np.pi)
        hop = 240
        grid = np.arange(0, out_len + hop, hop)
        cf = np.zeros(len(grid))
        have = np.zeros(len(grid))
        if c and smed and lmed:
            for i, t in enumerate(grid):
                ti = min(len(lf) - 1, int(t * len(lf) / max(out_len, 1)))
                si = min(len(s.f0) - 1, int(a + t / k))
                if lf[ti] > 0 and s.f0[si] > 0:
                    cf[i] = c * np.log2((lf[ti] / lmed) / (s.f0[si] / smed))
                    have[i] = 1
        cmax = opts.get("cmax", 2.5)
        cf = np.clip(cf, -cmax / 12, cmax / 12)
        ker = np.hanning(9)
        cf = np.convolve(cf * have, ker, "same") / np.maximum(np.convolve(have, ker, "same"), 1e-9)
        cf[np.convolve(have, ker, "same") < 1e-6] = 0
        logr = np.log2(base) + cf
        if vib:
            logr = logr + vib / 12 * np.sin(2 * np.pi * 5.3 * grid / V.RATE + phase)
        logr = np.clip(logr, -8 / 12 if adult else -5 / 12, 5 / 12)

        def time_map(t):
            return a + t / k

        def ratio(t):
            return float(2 ** np.interp(t, grid, logr))

        m = (s.marks >= a - 400) & (s.marks < b + 400)
        y = V.psola(s.x, s.marks[m], s.periods[m], s.voiced[m], out_len, time_map, ratio,
                    ADULT_FORMANT if adult else 1.0)
        if len(y) > want + int(0.01 * V.RATE):
            y = V.fade(y[:want], 0.0, 0.03)
        if trem:
            t = np.arange(len(y)) / V.RATE
            y *= 1 - 0.35 * (0.5 + 0.5 * np.sin(2 * np.pi * trem * t + phase))
        return y


# ============================================================================ the whole job


def read_wav16(path):
    """float32 samples of a mono 16-bit PCM WAV at RATE (the stdlib wave module; no soundfile here)."""
    import wave
    with wave.open(path, "rb") as w:
        if w.getnchannels() != 1 or w.getsampwidth() != 2 or w.getframerate() != V.RATE:
            raise VoiceError(f"{path}: not mono 16-bit {V.RATE} Hz")
        return np.frombuffer(w.readframes(w.getnframes()), "<i2").astype(np.float32) / 32768.0


def override_clips(folder, names, log=print):
    """{clip name: float32} of the finished clips in `folder` whose names are clips of the sets."""
    out = {}
    if not folder or not os.path.isdir(folder):
        return out
    for fn in sorted(os.listdir(folder)):
        name = fn[:-4]
        if fn.endswith(".wav") and name in names:
            try:
                out[name] = read_wav16(os.path.join(folder, fn))
            except (VoiceError, OSError, EOFError) as e:
                log(f"saria voice: {fn} not used ({e})")
    return out


def make_all(read_link_clip, link_clips, sources, log=print):
    """{Saria clip name: float32} for Link's clips `link_clips` [(clip name, adult)];
    `read_link_clip(name)` -> float32 at RATE."""
    mk = Maker(sources)
    clips = {}
    by_type = {}
    only = os.environ.get("COOP_SARIA_VOICE_ONLY")   # (development: a regex of the clips to make)
    for res, adult in sorted(link_clips):
        stem = clip_stem(res)
        if only and not re.search(only, stem):
            continue
        typ = (adult, re.sub(r"_?\d+(_alt(_\d+)?)?$", "", stem))
        x = read_link_clip(res)
        if x is None:
            continue
        out, used = mk.make(stem, x, by_type.get(typ, []), adult)
        by_type.setdefault(typ, []).extend(used)
        clips[saria_res(res, adult)] = out
    return clips, mk.log


def plan(slink_bytes):
    """(retarget {(new user, Link clip): Saria clip}, Link's clips to answer [(clip, adult)]): the
    child user's voice entries get the child set, the adult user's the adult set."""
    s = Slink(slink_bytes)
    retarget, todo = {}, set()
    for new, src in USERS:
        adult = new == ADULT_USER
        for _p, _k, res, _r, _ps in s.voice_calls(src):
            retarget[(new, res)] = saria_res(res, adult)
            todo.add((res, adult))
    return retarget, sorted(todo)


def build_files(read, log=print, encode=True):
    """Everything this module adds, from the game's files: {romfs path (without .zs): bytes} for
    the SLink file, group table, BarslistPack and the new BARS, plus a report. `read(path)` returns a romfs
    file's bytes (decompressed), or None."""
    slink_path = read.glob(SLINK_GLOB)
    list_path = read.glob(BARSLIST_GLOB)
    group_path = read.glob(GROUP_GLOB)
    if not group_path:
        raise VoiceError("no sound group table in the game files")
    if not slink_path or not list_path:
        raise VoiceError("no SLink file or BarslistPack in the game files")
    slink_old = read(slink_path)
    retarget, todo = plan(slink_old)
    sources = {}
    for name in sorted({seg[0] for pool in (STRONG, CALLS, SHORT, PAIN, STRAIN, SAD, BREATH, GASP, CALM, HAPPY, QUESTION, SCREAM)
                        for seg in pool}):
        raw = read(f"Sound/Resource/Stream/{SOURCE_GLOB}{name}.bwav")
        if raw is None:
            raise VoiceError(f"Saria's voice clip {SOURCE_GLOB}{name} is not in the game files")
        sources[name] = V.bwav_decode(raw)[1]
    inline = {}
    for age in ("Child", "Adult"):
        raw = read(f"Sound/Resource/Player_{age}.bars")
        if raw is None:
            raise VoiceError(f"no Sound/Resource/Player_{age}.bars")
        inline.update({n: bw for n, _a, bw in V.bars_entries(raw)})

    def link_clip(res):
        raw = read(f"Sound/Resource/Stream/{res}.bwav")
        if raw is not None:
            return V.bwav_decode(raw)[1]
        if res in inline:
            return V.bwav_decode(inline[res])[1]
        return None

    clips, made_log = make_all(link_clip, todo, sources, log)
    wanted = set(clips)
    clips_dir, picks_path = ai_sources()
    if picks_path:
        try:
            picks = read_picks(picks_path)
        except OSError as e:
            raise VoiceError(f"cannot read the picks file {picks_path}: {e}")
        wanted = {n for n, p in picks.items() if p == "ai"} & wanted
        log(f"saria voice: picks {picks_path}: {len(wanted)} AI clips picked")
    over = override_clips(clips_dir, wanted, log)
    if over:
        clips.update(over)
        log(f"saria voice: {len(over)} AI clips from {clips_dir} instead of the made ones")
    retarget = {k: v for k, v in retarget.items() if v in clips}
    if not encode:   # (review runs: the clips only)
        return {}, {"clips": len(clips)}, clips, made_log
    sets = {BARS_PATH: [], BARS_PATH_ADULT: []}
    for name in sorted(clips):
        bw, dec = V.make_bwav(clips[name])
        dst = BARS_PATH_ADULT if name.startswith(RES_PREFIX_ADULT) else BARS_PATH
        sets[dst].append((name, V.amta_build(name, *V.loudness_stats(dec)), bw))
    bars = {path: V.bars_build(ents) for path, ents in sets.items()}
    slink_new, rep = patch_slink(slink_old, retarget)
    barslist_new = patch_barslist(read(list_path))
    rep.update(clips=len(clips), bars_bytes={p: len(b) for p, b in bars.items()})
    log(f"saria voice: {len(sets[BARS_PATH])} child clips ({len(bars[BARS_PATH]) >> 10} KB), "
        f"{len(sets[BARS_PATH_ADULT])} adult clips ({len(bars[BARS_PATH_ADULT]) >> 10} KB), users "
        + ", ".join(f"{u} {rep[u]} voice entries" for u, _ in USERS))
    return {slink_path: slink_new, group_path: patch_groups(read(group_path)), list_path: barslist_new, **bars}, rep, clips, made_log


def rstb_size(path, data):
    extra = RSTB_EXTRA_BARS if path.endswith(".bars") else RSTB_EXTRA_DATA
    return ((len(data) + 31) & ~31) + extra


class RomfsReader:
    """read(path) -> bytes (the .zs copy decompressed) or None; glob(pattern) -> the newest match
    without .zs, for an extracted romfs folder."""

    def __init__(self, romfs, dicts):
        self.romfs, self.dicts = romfs, dicts

    def raw(self, path):
        for p, zs_ in ((path + ".zs", True), (path, False)):
            full = os.path.join(self.romfs, *p.split("/"))
            if os.path.isfile(full):
                with open(full, "rb") as f:
                    return f.read(), zs_
        return None, False

    def __call__(self, path):
        data, zs_ = self.raw(path)
        if data is None:
            return None
        return self.dicts.decompress(data) if zs_ else data

    def glob(self, pattern):
        import glob as g
        hits = sorted(g.glob(os.path.join(self.romfs, *pattern.split("/"))))
        if not hits:
            return None
        rel = os.path.relpath(hits[-1], self.romfs).replace(os.sep, "/")
        return rel[:-3] if rel.endswith(".zs") else rel


def write(build, romfs, out_romfs, dicts, table, log=print):
    """Writes the voice files into the mod romfs and their size-table rows. Returns the SLink users
    the Saria actors should name, {"Child": CoopSaria_Child, "Adult": CoopSaria_Adult}, or None
    (then they keep Link's voice, as before, and no adult Saria actors are made)."""
    if os.environ.get("COOP_SARIA_VOICE", "1") == "0":
        log("saria voice: off (COOP_SARIA_VOICE=0): the Saria puppets keep Link's voice")
        return None
    rd = RomfsReader(romfs, dicts)
    try:
        files, rep, _clips, _log = build_files(rd, log)
    except (VoiceError, V.SoundFormatError, ValueError, KeyError, IndexError, struct.error) as e:
        log(f"saria voice: left out ({e}); the Saria puppets keep Link's voice")
        return None
    for path, data in files.items():
        raw, zs_ = rd.raw(path)
        if raw is not None and zs_:
            blob, dst = build.recompress(dicts, raw, data), path + ".zs"
        elif raw is not None:
            blob, dst = data, path
        else:   # new: compressed as the game's own BARS are (zstd, no dictionary)
            blob, dst = dicts.compress(data), path + ".zs"
        build.write(os.path.join(out_romfs, *dst.split("/")), blob)
        size = rstb_size(path, data)
        if table.get(path) is None:
            table.add_new(path, size)
        else:
            table.set(path, max(table.get(path), size))
        log(f"saria voice: wrote {dst} ({len(data) >> 10} KB)")
    return {"Child": ACTOR_USER, "Adult": ADULT_USER}
