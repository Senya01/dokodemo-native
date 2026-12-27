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


def sustained_series(output, actor):
    """Match the 180 inputs and a further input from an independent slot load."""
    prefixes = ("Timed ", "Sustained actor ", "Conversation history ", "Play minute ", "Automatic return ",
                "Selection ", "Rejected ", "Contact ", "After contact ", "Cold session ", "After save day ")
    rows = [line for line in output.splitlines() if line.startswith(prefixes)
            or re.match(r"^Actor \d+ day ", line)]
    pos = 0

    def pending(prefix):
        return pos < len(rows) and rows[pos].startswith(prefix)

    def take(expression):
        nonlocal pos
        match = re.fullmatch(expression, rows[pos]) if pos < len(rows) else None
        if not match:
            raise ValueError(f"Missing event {pos + 1} for actor {actor}, expected {expression}")
        pos += 1
        return match.groups()

    def history(phase):
        fields = take(rf"Conversation history {phase} actor {actor} topics (\d+) cursor (\d+) digest ([0-9a-f]{{64}})")
        used, cursor = map(int, fields[:2])
        if used > 100 or cursor >= 100 or (used < 100 and cursor != used):
            raise ValueError("Invalid conversation history count or cursor")
        return used, cursor, fields[2]

    # Little-endian array header 0x90000064 followed by one hundred nil cells.
    empty = "28839e33bb13b096eabbc70eccbfeed1183d206254f4e77d24ff5eb0060c1b3b"
    initial = 2 if actor else 1
    cancelled = (0x8DBA, 0x8E05, 0x8E05, 0x8DA4, 0x8D2D)[actor]
    messages = answers = editors = returns = away = skips = idle = 0
    controls = 0
    pauses = []
    for cold, count in enumerate((180, 1)):
        prior = initial + 180 * cold
        take(f"Sustained actor {actor} resume {cold} input 6")
        source = history("input")
        hour, minute = map(int, take(rf"Actor {actor} day 1 contacts {prior} hour (\d+) minute (\d+)"))
        start = 60 * hour + minute
        if not (hour < 24 and minute < 60 and start + count < 1440):
            raise ValueError("Unexpected clock in sustained play")
        if not cold and source != (0, 0, empty):
            raise ValueError("This test requires a new profile with an unused ordinary history")
        if cold and (source != first_save or start != saved_minute):
            raise ValueError("The new room did not load the saved time and selection history")
        serial = last_frame = last_activity = 0
        for index in range(1, count + 2):
            lesson = index > count
            at = start + index
            control_step = 0
            lamp = False
            while pending("Timed room-control-request ") or pending("Timed scheduled-navigation "):
                route, step, value = take(
                    rf"Timed (room-control-request|scheduled-navigation) minute {at} step ([1-9]\d*) value (\d+)")
                if lesson or int(step) <= control_step:
                    raise ValueError("Timed room action outside its interval")
                control_step = int(step)
                if route == "room-control-request":
                    controls += 1
                    lamp |= int(value) == 162
            after_wait = None
            if pending("Timed pause "):
                activity_id, waiting, picked, started, _ = take(
                    rf"Timed pause minute {at} activity {last_activity} current (\d+) waiting (\d+) "
                    rf"selected (\d+) started (\d+) released 0 remaining 0 conversation {serial} "
                    r"active 0 topic (\d+) boundary 0 script 0")
                length, = take(rf"Timed resume minute {at} frames (\d+) activity {activity_id}")
                if (lesson or not lamp or waiting != "0" or picked != started or int(activity_id) <= last_activity
                        or not 1800 < int(length) <= 6400):
                    raise ValueError("Missing completion after the lighting command")
                after_wait = (int(activity_id), picked)
                pauses.append((at, int(picked), int(length)))
            automatic = pending("Automatic return ")
            if automatic:
                serial += 1
                take(f"Automatic return {serial} before input {index}")
                returns += 1
            serial += 1
            if not lesson:
                scene, active, command = take(
                    rf"Play minute {start+index} scene (\d+) activity ([1-9]\d*) command ([1-9]\d*|none) request {serial}")
                scene, active = int(scene), int(active)
                if scene > 19 or (automatic and scene) or active <= last_activity:
                    raise ValueError("Missing new activity before the player input")
                if after_wait is not None and (automatic or scene or after_wait != (active, command)):
                    raise ValueError("The next input did not belong to the completed activity")
                last_activity = active
                away += int(scene != 0)
                idle += int(command == "none")
            elif automatic:
                raise ValueError("Unexpected automatic return during the cancelled lesson")
            if actor:
                while True:
                    selected, = take(rf"Selection {serial} site [1-9a-f][0-9a-f]* topic ([1-9a-f][0-9a-f]*) row -?\d+")
                    if not pending("Rejected "):
                        break
                    take(f"Rejected {serial} topic {selected}")
                    skips += 1
            pc, shown, replies, typed, frame = take(
                rf"Contact {serial} topic ([1-9a-f][0-9a-f]*) last [0-9a-f]+ messages (\d+) answers (\d+) "
                r"editors (\d+) completed 1 frame (\d+)")
            activity, = take(rf"After contact {serial} activity (\d+) command [1-9]\d*")
            if int(frame) <= last_frame or int(activity) <= last_activity or (actor and pc != selected):
                raise ValueError("Conversation completion did not match the latest choice and activity")
            last_frame, last_activity = int(frame), int(activity)
            if lesson:
                if int(pc, 16) != cancelled or typed != "1":
                    raise ValueError("Missing the final lesson cancellation")
            else:
                if not int(shown):
                    raise ValueError("No line was shown")
                messages += int(shown)
                answers += int(replies)
                editors += int(typed)
        saved = history("output")
        if cold:
            changed, kept = map(int, take(rf"Cold session actor {actor} changed (\d+) retained (\d+)"))
            if (changed + kept != 100 or not kept or (source[1] + changed) % 100 != saved[1]
                    or saved[0] != min(100, source[0] + changed) or (changed == 0) != (source == saved)):
                raise ValueError("Cold play lost the resident's topic history")
        else:
            if saved[0] <= source[0] or saved[2] == source[2]:
                raise ValueError("The long visit did not add topics to the saved history")
            first_save = saved
            saved_minute = start + count
        diary, expected, resets = map(int, take(
            rf"After save day 1 contacts {prior+count} diary (\d+) expected (\d+) resets (\d+)"))
        if diary != expected or resets != (0 if cold else 18) or (cold and diary != first_diary + 1):
            raise ValueError("Unexpected diary count after sustained play")
        if not cold:
            first_diary = diary
        take(f"Sustained actor {actor} resume {cold} output 6 unchanged 6")
    if pos != len(rows):
        raise ValueError("Extra room activity after the cold session")
    # At minute 818 the lighting control hands off to an activity that
    # still owns the room at the old 1800-frame deadline.
    required = {2: (818, 445, 1840), 4: (818, 407, 1817)}
    if actor in required and required[actor] not in pauses:
        raise ValueError("The long lamp handoff was never observed")
    return {"timed_controls": controls, "extended_waits": len(pauses),
            "longest_wait": max((row[2] for row in pauses), default=0),
            "consecutive_contacts": 180, "cold_contacts": 1, "cold_resumes": 1, "history_rows": first_save[0],
            "unchanged_cells": kept, "resumed_activities": 183, "away_contacts": away, "idle_pauses": idle,
            "automatic_returns": returns, "topic_declines": skips, "messages": messages, "answers": answers,
            "editors": editors, "cancelled_lessons": 2, "diary_resets": 18, "saved_slots": 2}
