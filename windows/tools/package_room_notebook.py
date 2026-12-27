"""Package the word memo scene and the local friend notebook action labels."""
from pathlib import Path

from extract_bpar import BparArchive
from iso_reader import Region, require
from package_ui_scene import scene_media


def room_notebook_media(root, boot):
    destination = Path("assets/game/notebook")
    archive = BparArchive(root.payload(root.by_name("MKOTOBA.BPM")))
    files = scene_media(archive, "GUI/KOTOBA_MEMO/MEMO.CB2A", "memo-textures.bin",
                        "361af2782e34f1d8ad3c03b27519adfd7122622c21c9ab0445ccb3fe18ad9169",
                        "ad287b89cb36cb459caad2f64cf59301cf0e9d1f05fcb4486318ebf16fb5fbe0",
                        destination)
    # 2B004, 2B080, 2B03C and 2B3C8 use the details, delete, cancel and TRC strings.
    labels = bytearray()
    for address, length in ((0xD9CF0, 10), (0xD9D08, 14), (0xD9CFC, 10), (0xD9D28, 18)):
        text = boot.read(0x80 + address, length + 1)
        require(text[-1:] == b"\0" and b"\0" not in text[:-1], "Invalid friend notebook label")
        labels.extend(text[:-1])
    table = Region(bytes(labels))
    expected = "3b961394a81df88e74b0b55ed7e22946f014a9c7a894b9888d27172b6f7b4d74"
    require(table.sha256() == expected, "Unexpected friend notebook labels")
    files[destination / "friend-labels.bin"] = table, expected
    return files
