"""Prediction ring boundary tests with synthetic fields only."""
import struct
import unittest

from iso_reader import FormatError
from room_word_na_dictionary import learned_rows


def small_ring():
    # The record beginning on the last page spans the end of the ring.
    image = bytearray(64 + 4*32 + 4)
    struct.pack_into(">5I", image, 0x1c, 56, 64, 2, 4, 32)
    struct.pack_into(">H", image, 0x32, 3)
    struct.pack_into(">HH", image, 56, 3, 2)
    struct.pack_into(">BHH", image, 160, 1, (4 << 7) + 35, (5 << 7) + 25)
    image[165:192] = b"a"*27
    image[65:96] = b"a"*8 + b"b"*23
    image[97:99] = b"bb"
    struct.pack_into(">BHH1s", image, 128, 1, (6 << 7) + 1, 7 << 7, b"c")
    return image


class RingTest(unittest.TestCase):
    def test_wrapped_reading_and_writing(self):
        image = small_ring()
        expected = [(6, 7, b"c", b"c"), (4, 5, b"a"*35, b"b"*25)]
        self.assertEqual(learned_rows(image), expected)
        struct.pack_into(">H", image, 0x32, 0)
        self.assertEqual(learned_rows(image), expected[::-1])

    def test_incomplete_or_overlapping_rows_fail(self):
        for offset, byte in ((59, 3), (59, 1), (64, 1), (96, 3), (160, 0),
                             (162, 41), (164, 41), (0x33, 4), (0x2f, 4)):
            with self.subTest(offset=offset, byte=byte), self.assertRaises(FormatError):
                image = small_ring()
                image[offset] = byte
                learned_rows(image)
        for size in (0, 0x37, 64, 191, 195):
            with self.subTest(size=size), self.assertRaises(FormatError):
                learned_rows(small_ring()[:size])


if __name__ == "__main__":
    unittest.main()
