# SPDX-License-Identifier: GPL-3.0-or-later
"""Synthetic SLink calls and sound groups. No installed game is needed."""
import copy
from pathlib import Path
import struct
import sys
import unittest
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from puppet_pack import saria_voice as voice  # noqa: E402


def fixture():
    data = bytearray(0x60 + 24)
    pdt = bytearray(24 + 2 * 24)
    for i, param in enumerate((b"RuntimeAssetName", b"GroupName")):
        struct.pack_into("<Q", pdt, 24 + i * 24, len(pdt) - 72)
        pdt.extend(param + b"\0")
    pdt.extend(bytes(-len(pdt) % 8))
    struct.pack_into("<5I", pdt, 0, len(pdt), 0, 2, 0, 0)
    data.extend(pdt)
    names = bytearray()

    def add(text):
        address = len(names)
        names.extend(text.encode() + b"\0")
        return address

    for clip, group in (("Vo_PlTest", "PlayerVoice"), ("Vo_PlDemo", "DemoActor")):
        data.extend(struct.pack("<QII", 3, (1 << 24) | add(clip), (1 << 24) | add(group)))
    end = len(data)
    for i, (_, user) in enumerate(voice.USERS):
        struct.pack_into("<I", data, 0x60 + 4 * i, zlib.crc32(user.encode()))
        struct.pack_into("<Q", data, 0x68 + 8 * i, len(data))
        block = bytearray(160)
        struct.pack_into("<I", block, 8, 2)
        for j, key in enumerate(("Jump", "Cinematic")):
            struct.pack_into("<Q24xQ", block, 60 + j * 48, add(key), 16 * j)
        data.extend(block)
    struct.pack_into("<4s4I", data, 0, b"XLNK", len(data) + len(names), 0x22, 4, 2)
    struct.pack_into("<QQ", data, 0x18, end, end)
    struct.pack_into("<QI", data, 0x40, end, 2)
    struct.pack_into("<QQ", data, 0x50, len(data), len(data))
    return bytes(data + names)


class VoiceRouting(unittest.TestCase):
    def setUp(self):
        self.doc = {
            "GroupParam": {"PlayerVoice": {"GroupLimiter": {"Type": "Later", "PlayableSoundNum": 1}}},
            "GroupTree": {"Root": [{"World": [{"PlayerFolder": [{"Player": []}, {"PlayerVoice": []}]}]}]},
            "ManualDucking": {"Song": {"Targets": [{"TargetGroupName": "PlayerVoice", "Volume": 0.5},
                                                   {"TargetGroupName": "Actor", "Volume": 0.875}]}},
            "Pause": {"World": True},
        }

    def test_unchanged_groups_and_ducking(self):
        b = voice.byml_be()
        new = b.loads(voice.patch_groups(b.dumps(self.doc)))
        restored = copy.deepcopy(new)
        self.assertEqual(restored["GroupParam"].pop(voice.SARIA_GROUP), self.doc["GroupParam"]["PlayerVoice"])
        self.assertEqual(restored["GroupTree"]["Root"][0]["World"][0]["PlayerFolder"].pop(), {voice.SARIA_GROUP: []})
        self.assertEqual(restored["ManualDucking"]["Song"]["Targets"].pop(),
                         {"TargetGroupName": voice.SARIA_GROUP, "Volume": 0.5})
        self.assertEqual(restored, self.doc)
        self.assertRaises(voice.VoiceError, voice.add_voice_group, new)

    def test_independent_limited_voices(self):
        targets = {(name, src): dst for name, _ in voice.USERS
                   for src, dst in (("Vo_PlTest", "VoiceTest"), ("Vo_PlDemo", "VoiceDemo"))}
        table = voice.Slink(voice.patch_slink(fixture(), targets)[0])
        voice.add_voice_group(self.doc)

        def group(user, index):
            pos = table.calls(user)[index][2]
            return table.name(table.param_set(pos)[1]["GroupName"][1])

        for saria, link in voice.USERS:
            self.assertEqual(group(link, 0), "PlayerVoice")
            self.assertEqual(group(saria, 0), voice.SARIA_GROUP)
            self.assertEqual(group(saria, 1), group(link, 1))
            self.assertEqual(group(link, 1), "DemoActor")
            # Resolve 250 ms requests through the two generated 1-slot
            # limiters. New requests on the same group still supersede.
            for delta in (0, 130):
                for first, second in ((link, saria), (saria, link)):
                    slots = {}
                    for user, at in ((first, 0), (second, delta), (first, delta + 5)):
                        key = group(user, 0)
                        self.assertEqual(self.doc["GroupParam"][key]["GroupLimiter"],
                                         {"Type": "Later", "PlayableSoundNum": 1})
                        slots[key] = (user, at + 250)
                    self.assertEqual(set(slots.values()), {(first, delta + 255), (second, delta + 250)})


if __name__ == "__main__":
    unittest.main()
