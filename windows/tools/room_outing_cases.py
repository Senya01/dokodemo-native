"""Source roster excluding the starting destination and the separately tested roof."""

# Actor index, additional destinations, and the subset that requires a food
# lesson in the controlled first-day dictionary instead of an occupation.
EXTRA_OUTINGS = {
    "robo": (1, (1, 2, 3, 4, 6, 7, 8, 9, 10, 11, 14, 15, 16), (11, 15, 16)),
    "usagi": (2, (1, 2, 4, 5, 6, 7, 8, 9, 10, 11, 13, 14, 16), (11, 16)),
    "inu": (3, (1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 14, 17), (11,)),
    "kaeru": (4, (1, 2, 3, 4, 6, 7, 8, 9, 10, 13, 15, 18, 19), (15, 18)),
}

SCENE_START = (0, 1, 7, 13, 20, 26, 32, 38, 44, 51, 57, 63, 69, 75, 82, 88, 94, 100, 106, 112, 118)


def earned_places(actor):
    if actor == 0:
        return {*range(1, 12), 13, 17, 18}
    return {*EXTRA_OUTINGS[("robo", "usagi", "inu", "kaeru")[actor-1]][1], 12}


def familiar_offers(actor):
    """The starting location and the 14 other destinations in a repeat trip."""
    places = earned_places(actor) | {(12, 19, 3, 16, 11)[actor]}
    return {SCENE_START[k] + i: k for k in places for i in range(6 if k in (4, 13) else 5)}


# The first category list in each multi-category family used by these
# invitations. Values are the written word's fields 7 and 8 after the
# first reply to each subsequent question. Back has no dictionary entry.
_PERSON = ("Person", 4, 6)
_CELEBRITY = ("Celebrity", 1, 18)
_ROBOT = ("Robot", 2, 2)
_USE = ("Item to use", 8192, 2)
_WEAR = ("Item to wear", 8192, 8)
_VEHICLE = ("Vehicle", 16384, 0)
_FAMILIES = {
    0: (_CELEBRITY, _PERSON, ("Occupation", 8, 4), ("Description", 8, 26), _ROBOT,
        ("Activity", 32, 18), ("Place", 64, 32), ("Food or drink", 128, 2), ("Living thing", 512, 2),
        ("Music", 1024, 4), ("Something to watch", 2048, 2), ("Reading", 4096, 10), _USE, _WEAR,
        _VEHICLE, ("Expression", 32768, 24), ("Body part", 65536, 0), ("Illness", 131072, 0)),
    0x0000f: (_PERSON, _CELEBRITY, _ROBOT, ("Occupation", 8, 4), ("Description", 8, 4)),
    0x00030: (("With others", 32, 18), ("Without others", 16, 33)),
    0x00180: (("Food", 128, 2), ("Drink", 256, 0)),
    0x00005: (_CELEBRITY, _PERSON),
    0x07382: (("Food or drink", 128, 2), _USE, _WEAR, ("Book", 4096, 10), _VEHICLE, _ROBOT, ("Living thing", 512, 2)),
    0x04002: (_VEHICLE, _ROBOT),
    0x40040: (("Place name", 64, 32), ("Foreign country", 64, 1024)),
    0x06000: (_USE, _WEAR, _VEHICLE),
}

# Each unrestricted choice has its own follow-ups. Three destinations
# also ask one extra question before the resident sets out.
_FREE_COUNTS = (8, 7, 6, 7, 5, 7, 5, 6, 5, 5, 5, 5, 5, 4, 4, 6, 4, 4)

# Answer counts include the travel question and follow-ups. Even when
# two entries write the same bits they still have distinct menu positions.
_LESSONS = {
    descriptor: (mask, answers)
    for mask, answers, group in (
        (0, _FREE_COUNTS, (13, 22, 41, 46, 55, 73, 75, 100)),
        (0, tuple(n+1 for n in _FREE_COUNTS), (102, 109, 110)),
        (0x00005, (8, 7), (29, 45, 65, 70)),
        (0x0000f, (7, 8, 5, 6, 7), (3, 9)),
        (0x0000f, (8, 9, 6, 7, 8), (116,)),
        (0x00030, (7, 7), (16, 21, 25, 28, 104, 113)),
        (0x00030, (6, 6), (27, 36, 52, 59, 61, 108)),
        (0x00030, (6, 5), (35,)),
        (0x00030, (5, 5), (63,)),
        (0x00180, (5, 4), (38,)),
        (0x04002, (5, 6), (79, 83, 91)),
        (0x06000, (6, 5, 5), (64, 112)),
        (0x06000, (5, 4, 4), (97,)),
        (0x07382, (6, 5, 4, 5, 4, 5, 5), (1, 82, 90, 95, 101, 106)),
        (0x07382, (7, 6, 5, 6, 5, 6, 6), (4,)),
        (0x40040, (4, 4), (11, 33)),
    )
    for descriptor in group
}


def lesson_menu(descriptor):
    """Return the invitation mask and ordered (label, class, detail, answers) rows."""
    if descriptor not in _LESSONS:
        return 0, []
    mask, answers = _LESSONS[descriptor]
    # Two secondary destination conditions constrain the action subtype.
    override = {35: (26, 40), 63: (18, 17)}.get(descriptor)
    rows = [(label, kind, override[i] if override else detail, answers[i])
            for i, (label, kind, detail) in enumerate(_FAMILIES[mask])]
    return mask, rows + [("Back" if mask else "Start over", 0, 0, 2)]
