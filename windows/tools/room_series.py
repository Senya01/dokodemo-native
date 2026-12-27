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


def long_series(output, actor):
    """Match the 30 player inputs, lesson cancellation and saved counters."""
    prefixes = ("Play minute ", "Automatic return ", "Selection ", "Rejected ",
                "Contact ", "After contact ", "After save day ")
    rows = iter(line for line in output.splitlines() if line.startswith(prefixes)
                or re.match(r"^Actor \d+ day ", line))

    def take(expression):
        line = next(rows, "")
        match = re.fullmatch(expression, line)
        if not match:
            raise ValueError(f"Missing event for actor {actor}, expected {expression}")
        return match.groups()

    initial = 2 if actor else 1
    hour, minute = take(rf"Actor {actor} day 1 contacts {initial} hour (\d+) minute (\d+)")
    start = int(hour) * 60 + int(minute)
    last_frame = last_activity = total_messages = total_answers = total_editors = 0
    away = returns = empty = 0
    previous_scene = 0
    for i in range(1, 32):
        # The timed return can use a separate conversation serial. Do not
        # charge that system action to the player's contact counter.
        home = actor == 4 and i == 30
        if home:
            take("Automatic return 30 before input 30")
            returns += 1
        serial = i + returns
        if i <= 30:
            scene, active, command = take(
                rf"Play minute {start+i} scene (\d+) activity ([1-9]\d*) command ([1-9]\d*|none) request {serial}")
            scene, active = int(scene), int(active)
            empty += int(command == "none")
            if not (0 <= scene <= 19 and active > last_activity):
                raise ValueError(f"Missing fresh activity before request {serial}")
            if home and (scene or not previous_scene):
                raise ValueError("Missing transition from a destination back home")
            # The transfer now consumes the scene's own two sign selections.
            # Check the whole visit. A separate scene test covers the older
            # corner approach after 538 and its follow-up 539.
            if actor == 4 and (scene != (3 if 20 <= i < 30 else 0) or (i == 23 and command != "409")):
                raise ValueError("Missing Kaeru's visit to scene 3 or the conversation after activity 409")
            last_activity = active
            previous_scene = scene
            away += int(scene != 0)

        if actor:
            if actor == 3 and i == 3:
                take("Selection 3 site 67fac topic 4d85 row -1")
                take("Rejected 3 topic 4d85")
            chosen, = take(rf"Selection {serial} site [0-9a-f]+ topic ([0-9a-f]+) row -?\d+")
        pc, messages, answers, editors, frame = take(
            rf"Contact {serial} topic ([0-9a-f]+) last [0-9a-f]+ messages ([1-9]\d*) answers (\d+) "
            r"editors (\d+) completed 1 frame (\d+)")
        activity, = take(rf"After contact {serial} activity (\d+) command [1-9]\d*")
        if int(frame) <= last_frame or int(activity) <= last_activity or int(pc, 16) == 0:
            raise ValueError(f"No completed conversation and new activity for request {serial}")
        if actor and pc != chosen:
            raise ValueError(f"Completed a different topic at request {serial}")
        last_frame, last_activity = int(frame), int(activity)
        if i == 31:
            if editors != "1" or int(pc, 16) != (0x8DBA, 0x8E05, 0x8E05, 0x8DA4, 0x8D2D)[actor]:
                raise ValueError("Missing final lesson cancellation")
        else:
            total_messages += int(messages)
            total_answers += int(answers)
            total_editors += int(editors)
    diary = 2 if actor else 0
    take(f"After save day 1 contacts {initial+30} diary {diary} expected {diary} resets 3")
    if next(rows, None) is not None:
        raise ValueError("Unexpected extra room event")
    return {"consecutive_contacts": 30, "resumed_activities": 31, "away_contacts": away, "idle_pauses": empty,
            "automatic_returns": returns, "messages": total_messages, "answers": total_answers,
            "editors": total_editors, "cancelled_lessons": 1, "diary_resets": 3}
