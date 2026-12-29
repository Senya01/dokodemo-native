"""Prepare original ATRAC3 banks for every entry in the BOOT music table."""
from pathlib import Path
from struct import unpack_from

from audio_prepare import inspect_sgd, music_timing, riff_chunks, u32
from extract_bpar import BparArchive
from iso_reader import require


# 0xEA388 is the 25-entry pointer table in BOOT. The last member of
# each time group can be chosen when a previous bank would repeat.
TRACKS = {
    "BGM_TITLE": "56f5c34d4ce23281978241c72ac5e88bc64f548a7c6d7da69c9d2355019c397b",
    "BGM_GUIDE": "f156f5f2a0a115aa58f9d68de6c690b826986bf02540c3f7e2e59c476bf536de",
    "BGM_DAYORI": "43152cc623cae680539e91224177c0f1c41aecd8d058e7242aa222f6356a64d5",
    "BGM_BYE": "597d47b0f309a7049990b15797acc7372e455b6290e0ed8b71634bb9acff304c",
    "BGM_ENDING": "6efdfc1c58d7b912ac21d525f14d79907ee33f7b51f3bc4847ae1bffcce17c8d",
    "BGM_TSUSHIN": "3273e86bace1a560ac9bf23dc9f14df9e111b82c528ca6e9b78d690b18141f06",
    "asa1": "a97dbbd764ddf807c7f03dd41ff082f7166b89896774a4f2699574c3d0337b1f",
    "asa2": "fbe2ea3fc7d8ad6d97427149f17192ec2ea0049691fad251d8e78946aee4f394",
    "asa3": "aee297b78639853c51af909b0ff63d9159ac4e189d27f28f00db16dda3fe85d4",
    "hiru1": "f062c890aa32db0dfff5dd2430907ae35d5a21854cd6d82638099b53693d114b",
    "hiru2": "0410df1144b71d01aa9a46856530a04821b19b302e5df82c26ba42df6b349705",
    "hiru3": "66d806b88c60641d8543069625ed467aaecf9cb271895b6a9b7857b60864bf13",
    "hiru4": "9eff457144c5a30a7c37ada4c2953ee37162e0ecbfd9c93014b8cc6ab66d1c41",
    "hiru5": "be0bcf8312f88da1ef9e2f4f1c0e3d338f56e92d93e54424dbc01a097b7c777a",
    "hiru6": "e902a88f3750e3f1785fda469dfa54f0ee36a0f8faa8d7dec60c5cea381e22b5",
    "yuu1": "953230ff26168f6dca42318b15bbf526eacd7fe0c857b606f7b0633570f619ed",
    "yuu2": "5b82e13e8ab267e9bd773c2fbaa4d9131c816e1e8d46453dab8dafc185a11f8b",
    "yuu3": "ff1a4dc99b22a6336d5af3df9c64d896707c89434174f4a439a100d09744cce1",
    "yoru1": "6ff7bc7216ec1fc41fe9b7d1b31fb9bd9657356ede96834142722013abee1986",
    "yoru2": "53d8f37aa169b20e33899b0429c64b97127a8605f96500c8c22b499f3f578d6f",
    "yoru3": "16aeb215d9d302073d573276274809c5d988a3f896ae890639969880fcf2cee2",
    "yoru4": "263829d3d0be1aa18749a9a7a0c544fa98bcb9156e71b1fa77932f40eba373d3",
    "yoru5": "3ceeacf14b4baf247cd5419e0e28d5f06c777397413df0d1cc19ae771dd9221d",
    "yoru6": "4731f6bb7c7ba54f552b04584924f6dab309bea14ace77fa9c6999d5afb58a62",
    "yoru7": "28d35b2f042470aa195b4cd529bfe42328084073e0a009e89bfea42c86b9e2d8",
}


def music_banks(iso):
    boot = iso.read_file("PSP_GAME/SYSDIR/BOOT.BIN")
    for index, name in enumerate(TRACKS):
        offset = int.from_bytes(boot.read(0x80 + 0xEA388 + index * 4, 4), "little")
        require(boot.read(0x80 + offset, len(name) + 1) == name.encode("ascii") + b"\0",
                f"Unexpected music name at index {index}")
    for name, digest in TRACKS.items():
        bank = iso.read_file(f"PSP_GAME/USRDIR/data/sound/bgm/{name}.sgd")
        wave, = inspect_sgd(bank.read(0, bank.size))["waves"]
        require(wave["name"] == name and wave["data_sha256"] == digest, f"Unexpected room music {name}")
        yield name, wave, bank.subregion(wave["data_offset"], wave["data_size"])


def room_music(iso):
    return {Path(f"assets/audio/{name}.at3"): (audio, TRACKS[name])
            for name, _, audio in music_banks(iso)}


def clip_fields(name, chunks):
    fmt, fact = chunks.get("fmt ", b""), chunks.get("fact", b"")
    require(len(fmt) >= 16 and len(fact) >= 8, f"Missing audio format or timing for {name}")
    codec, channels, rate = unpack_from("<HHI", fmt)
    frames = u32(fact, 0)
    expected = 0xfffe if name == "SND0" else 0x270
    require(codec == expected and channels == 2 and rate == 44100 and frames > 0,
            f"Unexpected disc audio format for {name}")
    return dict(id=name, path=f"assets/native/audio/pcm/{name}.wav", frames=frames,
                channels=channels, sample_rate=rate, loop_start=-1, loop_end=-1)


def disc_catalog(iso):
    """Build the same catalog as audio_prepare without materializing any audio files."""
    # The converter visits this directory in ISO record order, not BOOT playback order.
    order = [Path(entry.path).stem for entry in sorted(iso.files, key=lambda e: e.record_offset)
             if entry.path.startswith("PSP_GAME/USRDIR/data/sound/bgm/") and entry.path.endswith(".sgd")]
    require(len(order) == len(TRACKS) and set(order) == TRACKS.keys(), "Incomplete music directory")
    tracks = {}
    for name, wave, stream in music_banks(iso):
        chunks = riff_chunks(stream.read(0, stream.size))
        clip = clip_fields(name, chunks)
        require(wave["codec"] == 4 and wave["sample_rate"] == clip["sample_rate"]
                and wave["channels"] == clip["channels"], f"SGXD stream format mismatch for {name}")
        music_timing(wave, chunks, name)
        clip.update(loop_start=wave["loop_start"], loop_end=wave["loop_end"])
        tracks[name] = clip

    # The second icon entry aliases the same PCM. Check the actual two sources.
    opening = iso.read_file("PSP_GAME/SND0.AT3")
    data = BparArchive(iso.read_file("PSP_GAME/USRDIR/data/DATA.BP"))
    common = BparArchive(data.payload(data.by_name("DATA.BPM")))
    saved = common.payload(common.by_name("ICON/SND0.AT3"))
    require(saved.size == opening.size and saved.sha256() == opening.sha256(),
            "Savedata icon sound differs from the opening")
    icon = clip_fields("SND0", riff_chunks(opening.read(0, opening.size)))
    return [tracks[name] for name in order] + [icon, dict(icon, id="savedata_SND0")]
