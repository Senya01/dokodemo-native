"""Verify the first saved session in a room-continuity transcript."""

import re


# Catalog site, first callback, first row, ordinary fallback site and dispatcher.
SELECTORS = {
    1: (0x665DE, 0x6260D, 38, 0x67E98, 0x5BDB8),
    2: (0x625A4, 0x4F919, 7, 0x63DC1, 0x6206E),
    3: (0x65935, 0x51D23, 62, 0x67FD1, 0x654E7),
    4: (0x664AB, 0x54F82, 7, 0x67DCA, 0x66058),
}


def first_series(output, actor):
    """Match each selection to its completion and next activity before the first save."""
    rows = iter(line for line in output.splitlines() if line.startswith(
        ("Selection ", "Rejected ", "Contact ", "After contact ", "After save day ")) or
        re.match(r"^Actor \d+ day ", line))

    def take(expression):
        line = next(rows, "")
        match = re.fullmatch(expression, line)
        if not match:
            raise ValueError(f"Missing or displaced room event for actor {actor}, expected {expression}")
        return match.groups()

    take(rf"Actor {actor} day 1 contacts {2 if actor else 1} hour \d+ minute \d+")
    previous_frame = previous_activity = 0
    catalog = []
    ordinary = 0
    skipped = 0
    for number in range(1, 14):
        if actor:
            # The film lesson has a confirmed reading. Inu's third contact
            # checks it, returns false, then enters the ordinary dispatcher.
            if actor == 3 and number == 3:
                take("Selection 3 site 67fac topic 4d85 row -1")
                take("Rejected 3 topic 4d85")
                skipped += 1
            site, chosen, row = take(rf"Selection {number} site ([0-9a-f]+) topic ([0-9a-f]+) row (-?\d+)")
            if actor == 3 and number == 3 and (site, chosen, row) != ("67fd1", "654e7", "-1"):
                raise ValueError("Missing fallback after the ineligible reading")
        topic, editors, frame = take(
            rf"Contact {number} topic ([0-9a-f]+) last [0-9a-f]+ messages [1-9]\d* answers \d+ "
            r"editors (\d+) completed 1 frame (\d+)")
        activity, = take(rf"After contact {number} activity (\d+) command [1-9]\d*")
        if int(frame) <= previous_frame or int(activity) <= previous_activity:
            raise ValueError(f"No new activity for contact {number}")
        previous_frame, previous_activity = int(frame), int(activity)
        pc = int(topic, 16)
        if actor and topic != chosen:
            raise ValueError(f"Contact {number} did not complete its selected topic")
        if number == 13:
            if editors != "1" or pc != (0x8DBA, 0x8E05, 0x8E05, 0x8DA4, 0x8D2D)[actor]:
                raise ValueError("Missing lesson cancellation")
        elif actor:
            site, row = int(site, 16), int(row)
            register, first, initial_row, entry, fallback = SELECTORS[actor]
            if number == 1 and (site, pc, row) != (register, first, initial_row):
                raise ValueError("Missing first calendar callback")
            if site == register and row >= 0 and pc != fallback:
                catalog.append(row)
            elif (site, pc, row) == (entry, fallback, -1):
                ordinary += 1
            else:
                raise ValueError(f"Unknown room selection at contact {number}")
        elif number == 10 and pc != 0x85A28:
            raise ValueError("Missing Toro's tenth contact")

    take("After save day 1 contacts 14 diary 4 expected 4 resets 1" if actor else
         "After save day 1 contacts 13 diary 13 expected 13 resets 0")
    result = {"consecutive_contacts": 12, "first_session_activities": 13}
    if actor:
        if not ordinary or len(set(catalog)) < 2:
            raise ValueError("Expected distinct calendar topics and the ordinary fallback")
        result.update(catalog_picks=len(catalog), fallback_picks=ordinary, reading_skips=skipped)
    return result
