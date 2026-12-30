"""Source roster excluding the starting destination and the separately tested roof."""

# Actor index, additional destinations, and the subset that requires a food
# lesson in the controlled first-day dictionary instead of an occupation.
EXTRA_OUTINGS = {
    "robo": (1, (1, 2, 3, 4, 6, 7, 8, 9, 10, 11, 14, 15, 16), (11, 15, 16)),
    "usagi": (2, (1, 2, 4, 5, 6, 7, 8, 9, 10, 11, 13, 14, 16), (11, 16)),
    "inu": (3, (1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 14, 17), (11,)),
    "kaeru": (4, (1, 2, 3, 4, 6, 7, 8, 9, 10, 13, 15, 18, 19), (15, 18)),
}

REPEAT_WORD_CLASSES = (
    "Celebrity", "Robot", "Person", "Occupation or description", "Action", "Activity", "Place",
    "Food", "Drink", "Living thing", "Music", "Something to watch", "Reading", "Item", "Vehicle",
    "Expression", "Body part", "Illness",
)
REPEAT_WORD_MESSAGES = (0x3fee, 0x3ff1, 0x402d, 0x4038, 0x3f1c)


def repeat_lesson_roles():
    """Distinct (category, subtype, role) triples from the free lesson answers."""
    details = (
        (3, 18, 20, 24, 34, 66, 130, 258, 514), (2,), (3, 6, 14, 18, 34), (4, 11, 26, 42),
        (17, 33, 34, 36, 40, 65), (17, 18, 20, 24, 33, 34, 36, 40, 50, 80, 96),
        (1, 6, 10, 18, 32, 1024, 2048, 12288, 20480, 36864, 69632), (1, 2, 4), (0,),
        (1, 2, 4), (1, 2, 4), (1, 2, 4, 8, 20, 36, 68), (9, 10, 12), (2, 3, 6, 8),
        (0,), (1, 2, 4, 24, 40, 72, 136), (0,), (0,),
    )
    people = (41, 73, 137, 262, 265)
    named = {(1, 18): people, (1, 20): (256,), (1, 24): (256,),
             (2, 2): (6, 9, 16), (4, 6): people, (8, 4): people + (272,), (8, 26): people + (272,)}
    return [(1 << n, detail, role) for n, options in enumerate(details) for detail in options
            for role in named.get((1 << n, detail), (265,) if n < 4 else (0,))]


def repeat_word_groups():
    groups = [[] for _ in REPEAT_WORD_CLASSES]
    for kind, detail, role in repeat_lesson_roles():
        groups[kind.bit_length() - 1].append((detail, role))
    return groups


SCENE_START = (0, 1, 7, 13, 20, 26, 32, 38, 44, 51, 57, 63, 69, 75, 82, 88, 94, 100, 106, 112, 118)


def earned_places(actor):
    if actor == 0:
        return {*range(1, 12), 13, 17, 18}
    return {*EXTRA_OUTINGS[("robo", "usagi", "inu", "kaeru")[actor-1]][1], 12}


def manual_destinations(actor):
    """Map the shuffled menu's descriptor IDs to scenes, including rows without prompts."""
    start = (12, 19, 3, 16, 11)[actor]
    # SCENE_START gives the first invitation. The personal workplace and
    # school rows precede the invitations for the same scene.
    first = list(SCENE_START)
    first[4], first[9] = 19, 50
    result = {i: k for k in earned_places(actor) | {start} for i in range(first[k], first[k+1])}
    result.update({118 + 3*actor + n: start for n in range(3)})
    return result


def familiar_offers(actor):
    """The starting location and the 14 other destinations in a repeat trip."""
    places = earned_places(actor) | {(12, 19, 3, 16, 11)[actor]}
    return {SCENE_START[k] + i: k for k in places for i in range(6 if k in (4, 13) else 5)}


# At the selector return, before any follow-up taught in _FAMILIES.
SUBTYPE_INDEX = 294
SUBTYPE_ENTRIES = (0x7e75, 0x7ec0, 0x7ec0, 0x7e5f, 0x7de8)
# Rows of the first menu in switch order. A tuple is (class, detail),
# None is Back. The first row of two menus asks about food or drinks.
SUBTYPE_RESULTS = {
    15: ((4, 0), (1, 0), (2, 0), (8, 4), (8, 0), None),
    48: ((32, 0), (16, 0), None),
    384: ((128, 0), (256, 0), None),
    5: ((1, 0), (4, 0), None),
    0x3180: ("food", (8192, 0), (8192, 8), (4096, 8), None),
    0x7382: ("food", (8192, 2), (8192, 8), (4096, 0), (16384, 0), (2, 0), (512, 0), None),
    0x4002: ((16384, 0), (2, 0), None),
    0x40040: ((64, 32), (64, 1024), None),
    0x6000: ((8192, 2), (8192, 8), (16384, 0), None),
}


def subtype_cases():
    """One direct test per top-level and nested answer in selector order."""
    for actor, selector in enumerate(SUBTYPE_ENTRIES):
        for arm, (key, rows) in enumerate(SUBTYPE_RESULTS.items(), 1):
            cases = []
            for first, target in enumerate(rows):
                answers = SUBTYPE_RESULTS[384] if target == "food" else (target,)
                cases.extend((first, second, result) for second, result in enumerate(answers))
            yield f"lesson_selector_{actor}_{arm}", actor, selector, arm, key, tuple(cases)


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


# A fixed class skips the class list. Its first question either narrows
# the meaning, chooses a form of address, or confirms the proposed word.
_ADDRESS = ("No suffix", "San", "Chan", "Kun", "Sama", "Sensei", "Custom suffix")
_FIXED = {}


def _add_fixed(destinations, kind, labels, details, answers, last="Back"):
    rows = list(zip(labels, (kind,)*len(labels), details, answers, strict=True))
    for destination in destinations:
        if destination in _FIXED or destination in _LESSONS:
            raise ValueError(f"Duplicate invitation {destination}")
        _FIXED[destination] = kind, rows + [(last, 0, 0, 2)]


for _ids, _kind, _answers in (
    ((17, 24, 40, 53, 76), 1, 7), ((84, 85), 1, 8),
    ((10, 14, 15, 54, 60, 71, 103), 8, 5),
    ((23, 69, 77, 115), 8, 6), ((34, 47, 72), 8, 7),
):
    _add_fixed(_ids, _kind, _ADDRESS, (18 if _kind == 1 else 4,)*7,
               (_answers,)*6 + (_answers+1,), "Start over")

_DIRECTION = ("Act on someone", "Receive the action", "Both")
_FOOD = ("Dish", "Ingredient", "Other")
_OBJECT = ("Item to use", "Item to wear", "Other")
_add_fixed((42,), 32, _DIRECTION, (80, 96, 112), (5, 5, 5))
_add_fixed((96,), 32, _DIRECTION, (18, 34, 50), (5, 5, 5))
_add_fixed((2, 94), 64, ("Restaurant", "Brand store", "Other shop"), (6, 10, 18), (4, 4, 4))
_add_fixed((30, 44, 48), 64, ("Place name", "Organization", "Shop", "Foreign country", "Event", "Other"),
           (32, 20480, 6, 1024, 2048, 1), (5, 6, 6, 5, 5, 5))
_add_fixed((7, 67, 89), 128, _FOOD, (2, 4, 1), (5, 5, 5))
_add_fixed((88,), 128, _FOOD, (2, 4, 1), (4, 4, 4))
_add_fixed((78,), 8192, _OBJECT, (2, 8, 1), (5, 4, 4))
_add_fixed((114,), 8192, _OBJECT, (2, 8, 1), (6, 5, 5))
for _ids, _kind, _detail, _answers in (
    ((8,), 64, 6, 3), ((20,), 64, 12288, 4), ((51, 57), 64, 20480, 4),
    ((26,), 256, 0, 3), ((58, 92), 512, 2, 3), ((98,), 4096, 2, 4),
    ((5, 66), 8192, 8, 4), ((32, 39, 80, 86, 107), 65536, 0, 4),
):
    _add_fixed(_ids, _kind, ("Confirm",), (_detail,), (_answers,), "Start over")


def fixed_class(descriptor):
    return descriptor in _FIXED


def lesson_menu(descriptor):
    """Return the invitation mask and ordered (label, class, detail, answers) rows."""
    if fixed_class(descriptor):
        return _FIXED[descriptor]
    if descriptor not in _LESSONS:
        return 0, []
    mask, answers = _LESSONS[descriptor]
    # Two secondary destination conditions constrain the action subtype.
    override = {35: (26, 40), 63: (18, 17)}.get(descriptor)
    rows = [(label, kind, override[i] if override else detail, answers[i])
            for i, (label, kind, detail) in enumerate(_FAMILIES[mask])]
    return mask, rows + [("Back" if mask else "Start over", 0, 0, 2)]
