"""Source roster excluding the starting destination and the separately tested roof."""

# Actor index, additional destinations, and the subset that requires a food
# lesson in the controlled first-day dictionary instead of an occupation.
EXTRA_OUTINGS = {
    "robo": (1, (1, 2, 3, 4, 6, 7, 8, 9, 10, 11, 14, 15, 16), (11, 15, 16)),
    "usagi": (2, (1, 2, 4, 5, 6, 7, 8, 9, 10, 11, 13, 14, 16), (11, 16)),
    "inu": (3, (1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 14, 17), (11,)),
    "kaeru": (4, (1, 2, 3, 4, 6, 7, 8, 9, 10, 13, 15, 18, 19), (15, 18)),
}
