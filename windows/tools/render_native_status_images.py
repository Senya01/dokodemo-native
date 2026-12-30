"""Render GitHub-readable images from the same data as the interactive map."""
from html import escape


def format_progress_percent(success: int, total: int) -> str:
    return f"{success / total:.1%}".replace(".0%", "%")


def acceptance_counts(verification: dict) -> tuple[int, int]:
    results = verification["states"].values()
    return sum(status == "passed" for status in results), len(results)


def _badge(title: str, success: int, total: int, scope: str, complete: bool, stale=False) -> str:
    percent = "Recheck" if stale else format_progress_percent(success, total)
    label = escape(f"{title} needs rechecking" if stale else f"{title} {percent}, {success} of {total} {scope}")
    color = "#257944" if complete else "#e8ba25"
    ink = "#fff" if complete else "#171717"
    return f"""<svg xmlns="http://www.w3.org/2000/svg" width="187" height="25" viewBox="0 0 187 25" role="img" aria-label="{label}">
  <title>{label}</title>
  <clipPath id="badge"><rect width="187" height="25" rx="4"/></clipPath>
  <g clip-path="url(#badge)">
    <rect width="121" height="25" fill="#444b55"/>
    <rect x="121" width="66" height="25" fill="{color}"/>
  </g>
  <g font-family="Verdana, sans-serif" font-size="11" text-anchor="middle">
    <text x="60.5" y="16.5" fill="#fff">{escape(title)}</text>
    <text x="154" y="16.5" fill="{ink}" font-weight="bold">{percent}</text>
  </g>
</svg>
"""


def badge_svg(verification: dict) -> str:
    passed, total = acceptance_counts(verification)
    return _badge("Windows checks", passed, total, "requirements verified", verification["ready"],
                  bool(verification["stale"]))


def code_badge_svg(code: dict) -> str:
    entries = [entry for group in code["groups"] if group["kind"]=="dispatch" for entry in group["items"]]
    matched = sum(bool(entry["lines"]) for entry in entries)
    return _badge("KSC room code", matched, len(entries), "dispatch IDs with a native branch",
                  matched==len(entries))


def text(x, y, value, size=13, color="#edf3f8", end=False, center=False):
    anchor = ' text-anchor="end"' if end else ' text-anchor="middle"' if center else ""
    return f'<text x="{x}" y="{y}" font-size="{size}" fill="{color}"{anchor}>{escape(value)}</text>'


def rectangle(x, y, width, height, color):
    return f'<rect x="{x}" y="{y}" width="{width}" height="{height}" fill="{color}"/>'


def map_badge_svg(progress: dict) -> str:
    implemented, exact, features = (progress[key] for key in ("implemented", "exact", "features"))
    passed, checks = progress["passed"], progress["checks"]
    basic_percent = format_progress_percent(implemented, features)
    exact_percent = format_progress_percent(exact, features)
    stale = progress["stale"]
    acceptance_percent = "Recheck" if stale else format_progress_percent(passed, checks)
    linked, commands = progress["linked"], progress["commands"]
    code_percent = format_progress_percent(linked, commands)
    label = (f"Native code links {code_percent} ({linked}/{commands}), "
             f"basic or better {basic_percent} ({implemented}/{features}), "
             f"byte-exact {exact_percent} ({exact}/{features}), "
             f"Windows build verification {acceptance_percent} ({passed}/{checks})")
    green = ("#197440", "#fff")
    amber = ("#efbe60", "#10161d")
    tests = "pending" if stale else f"{progress['test_passes']}/{progress['tests']}"
    segments = (
        ("Code links", 83, "#333f4d", "#fff"),
        (f"{code_percent}  {linked}/{commands}", 121, *(green if linked == commands else amber)),
        (f"Basic+ {basic_percent}", 102, *(green if implemented == features else amber)),
        (f"Byte-exact {exact_percent}", 112, "#245486", "#fff"),
        (f"Windows checks {acceptance_percent}", 160, *(green if passed == checks else amber)),
        (f"CTest {tests}", 113, "#333f4d", "#fff"),
    )
    if not stale and progress.get("script_positions"):
        for caption, key, total, length in (("Scripts", "script_hits", "script_positions", 105),
                                           ("Outcomes", "branch_hits", "branch_options", 120)):
            hits, options = progress[key], progress[total]
            fraction = format_progress_percent(hits, options)
            label += f", {caption.lower()} {fraction} ({hits:,}/{options:,})"
            segments += ((f"{caption} {fraction}", length, *(green if hits == options else amber)),)
    width = sum(segment[1] for segment in segments)
    elements = [f'<title>{escape(label)}</title>',
                f'<clipPath id="badge"><rect width="{width}" height="25" rx="4"/></clipPath>',
                '<g clip-path="url(#badge)" font-family="Verdana,sans-serif" text-anchor="middle">']
    x = 0
    for caption, size, color, ink in segments:
        elements.extend((rectangle(x, 0, size, 25, color),
                         text(x + size / 2, 16.5, caption, 11, ink)))
        x += size
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="25" '
            f'viewBox="0 0 {width} 25" role="img" aria-label="{escape(label)}">\n'
            + "\n".join(elements) + "\n</g>\n</svg>\n")


def calendar_shade(row):
    return "ABCD"[sum(row["paths"] >= limit for limit in (10, 50, 100))]


def dense_panels(svg, left, top, width, gap, grid, palette, step, kind):
    """Fit source tables across one row without resizing individual cells."""
    padding = 6
    space = width - gap * (len(grid)-1) - 2*padding*len(grid)
    # Even small guest banks need room for the name and numerator.
    minimum = (89 + step) // step
    columns = {name: minimum for name in grid}
    for _ in range(space//step - sum(columns.values())):
        name = max(grid, key=lambda actor: len(grid[actor])/columns[actor])
        columns[name] += 1
    height = 30 + step*max((len(c)+columns[k]-1)//columns[k] for k, c in grid.items())
    size = step-1
    for name, cells in grid.items():
        cols = columns[name]
        panel = cols*step + 2*padding
        accepted = {"cue": "BGTA", "motion": "DRTN", "activities": "RPW", "approach": "TWDCM",
                    "mood-times": ("same", "ready", "approach", "both"),
                    "wide-limit": "NWEB", "follow-limit": "NWEB", "walk-frame": "NWFB", "greet-gap": "CFR",
                    "pose-wide": "NF", "pose-follow": "NF",
                    "side-wide": "NAF", "side-follow": "NAF",
                    "speech-wide": "NAF", "speech-follow": "NAF", "dialogue": "NAF",
                    "rotation": "AB", "outings": "AB", "framing": "RG", "guest": "ABCDEF", "recap": "RGPS", "phrase": "ABC", "name": "ABC", "familiar": "NPCR", "species": "NUE", "repeat-words": "YN", "stories": "NRAQSDC", "imported": "DWR", "phone": "AB", "wheel": "AB", "replies": "PCAR", "souvenir": "SRD", "attention": "TWD", "posture": "WRAD", "invite": "ABCD", "recall": "DA", "guest-profile": "SQT", "calendar-words": "PBL", "interview": "SQT", "excursion": "VRB", "selector-trace": "H", "selector-answer": "AFB", "addressed": "QTDR", "calendar": "ABCD", "first-calendar": "ABCD", "household": "A", "history": "SP", "card": "PSRBL", "present": "KDLT", "letter": "ABCD", "topic": "ABG", "selection": "BCD", "endings": "FRBP", "returns": "AD", "topic-decisions": "3", "question": "ABC", "procedure": "AB", "decision": "A", "pairing": "A", "word": "A", "switch": "A", "call": "ABM"}[kind]
        reached = sum(v in accepted for v in cells)
        eligible = len(cells) - (cells.count("-") if kind == "pairing" else 0)
        svg.extend((rectangle(left, top, panel, height, "#1b242c"), text(left+padding, top+16, name, 12),
                    text(left+panel-padding, top+16, f"{reached:,}/{eligible:,}", 11, "#d0e0ec", end=True)))
        # Every stroke is one square. Group by color to keep GitHub's image small.
        strokes = {key: [] for key in palette}
        for i, stage in enumerate(cells):
            x = left+padding + i%cols * step
            y = top+23 + i//cols * step + size/2
            strokes[stage].append(f"M{x} {y:g}h{size}")
        for key, items in strokes.items():
            if not items:
                continue
            color, label = palette[key]
            title = escape(f"{name} · {len(items):,} · {label}")
            svg.append(f'<path data-series="{kind}" data-count="{len(items)}" '
                       f'stroke="{color}" stroke-width="{size}" shape-rendering="crispEdges" '
                       f'fill="none" d="{"".join(items)}"><title>{title}</title></path>')
        left += panel+gap
    return top+height+gap


def selection_states(cells):
    """One procedure per cell, even when several choices visited it."""
    states = []
    for cell in cells:
        flags = int(cell, 16)
        if flags & 1:
            states.append("A" if flags == 1 else "B")
        elif flags:
            states.append("D" if flags == 8 else "C")
    return "".join(states)


def procedure_states(packed, digits=7):
    if digits not in (7, 8, 9) or len(packed) % digits:
        raise ValueError("Invalid procedure map width")
    stages = []
    for pos in range(0, len(packed), digits):
        value = int(packed[pos:pos+digits], 16)
        size, hits = value & 1023, value >> 12 & 1023
        stages.append("A" if hits == size else "B" if hits else "C" if value & 1024 else "-")
    return "".join(stages)


def decision_states(procedures, outcomes):
    """The same ordinal and palette as the offline conditional jump map."""
    states = []
    for proc, row in zip(procedures, outcomes, strict=True):
        if proc == "-" and row.strip("0"):
            raise ValueError("Conditional outcome outside the program")
        stages = {"0": "-" if proc == "-" else "C", "1": "B", "2": "B", "3": "A"}
        states.extend(stages[digit] for digit in row)
    return "".join(states)


def topic_decisions(script, digits):
    packed = script["procedures"]
    return (row for i, row in enumerate(script["decisions"])
            if int(packed[i*digits:(i+1)*digits], 16) & 2048)


def pairing_states(script, digits):
    """One cell per topic. A topic with no local condition stays gray."""
    return "".join("-" if not row else "A" if set(row) == {"3"} else "B"
                   for row in topic_decisions(script, digits))


def word_states(script, digits):
    """Filter original branch outcomes to the ordinary word lookup positions."""
    ordinary = topic_decisions(script, digits)
    stages = {"0": "C", "1": "F", "2": "J", "3": "A"}
    return "".join(stages[taken] for flags, row in zip(script["word_checks"].split("."), ordinary, strict=True)
                   for bit, taken in zip(flags, row, strict=True) if bit == "1")


def switch_states(procedures, outcomes, draw_defaults=None):
    """Show every case and the final default in declaration order."""
    states = []
    position = 0
    for proc, row in zip(procedures, outcomes, strict=True):
        if not row:
            continue
        for arms in row.split("."):
            if not 1 <= len(arms) <= 64 or set(arms) - {"0", "1"} or proc in "C-" and "1" in arms:
                raise ValueError("Invalid switch choices")
            missed = "-" if proc == "-" else "B" if "1" in arms else "C"
            states.extend("A" if arm == "1" else missed for arm in arms)
            if draw_defaults is not None:
                if position >= len(draw_defaults) or draw_defaults[position] not in "01":
                    raise ValueError("Invalid default classification")
                if draw_defaults[position] == "1":
                    if len(arms) < 2 or arms.endswith("1"):
                        raise ValueError("Bounded draw selected its default")
                    states[-1] = "D"
                position += 1
    if draw_defaults is not None and position != len(draw_defaults):
        raise ValueError("Extra default classification")
    return "".join(states)


def call_states(procedures, outcomes):
    """The low pair in each status records the observed call outcomes."""
    states = []
    for proc, row in zip(procedures, outcomes, strict=True):
        for digit in row:
            if digit not in "01234689ab":
                raise ValueError("Invalid call result")
            value = int(digit, 16) & 3
            if (not value and proc == "A") or (value and proc in "C-"):
                raise ValueError("Call observation disagrees with its procedure")
            states.append(("-" if proc == "-" else "C", "A", "B", "M")[value])
    return "".join(states)


def topic_results(columns):
    """Combine the seven sweeps while keeping a direct return on a guarded rank."""
    if len(columns) != 7:
        raise ValueError("Incomplete topic histories")
    result = []
    for row in zip(*columns, strict=True):
        flags = 0
        for value in row:
            if type(value) is not int or not 1 <= value <= 7:
                raise ValueError("Bad topic outcome")
            flags |= value
        if flags & 4:
            result.append("G" if flags & 1 else "H")
        else:
            result.append({1: "A", 2: "C", 3: "B"}[flags])
    return "".join(result)


def draw_controller(svg, left, top, counts, buttons, keys):
    """Expand checked software inputs without counting them as hardware tests."""
    muted = "#aec6db"
    green, blue = "#39b873", "#84bdc8"
    width, height = 272, 289
    svg.append(rectangle(left, top, width, height, "#1b242c"))

    def matrix(name, x, y, cols, size, total, ink, title):
        # One horizontal stroke per tile with a one-pixel gutter.
        step = size + 1
        path = "".join(f"M{x+i%cols*step} {y+i//cols*step+size/2:g}h{size}" for i in range(total))
        svg.append(f'<path data-series="controller" data-field="{name}" data-count="{total}" '
                   f'stroke="{ink}" stroke-width="{size}" shape-rendering="crispEdges" '
                   f'fill="none" d="{path}"><title>{escape(title)}</title></path>')

    svg.append(text(left+8, top+17, "Game combinations", 12))
    svg.append(text(left+width-8, top+17, "000 to FFF", 11, muted, end=True))
    matrix("buttons", left+8, top+25, 64, 3, counts["chords"], green, "All 12-bit game button values")

    table = left+width+9
    svg.append(rectangle(table, top, 347, height, "#1b242c"))
    for offset, label in ((10, "Button"), (116, "Key"), (172, "XInput"), (232, "Raw"), (291, "Game")):
        svg.append(text(table+offset, top+17, label, 12))
    for bit, name in enumerate(buttons):
        y = top+40+21*bit
        svg.append(text(table+10, y, name, 12, muted))
        svg.append(text(table+116, y, keys[bit], 12, "#d8efff"))
        for offset, word in ((172, "host"), (232, "raw"), (291, "delivered")):
            value = counts[f"{word}_{bit}"]
            svg.append(text(table+offset, y, f"0x{value:04X}", 12))

    axes = table+347+9
    svg.append(rectangle(axes, top, width-7, height, "#1b242c"))
    for col, axis in enumerate(("x", "y")):
        x = axes+9+127*col
        svg.append(text(x, top+17, "Stick " + axis.upper(), 12))
        matrix(axis, x, top+25, 16, 6, counts["bins"], blue, f"All 256 output bytes for stick {axis.upper()}")
        for i, edge in enumerate(("first", "last")):
            n = counts[f"{axis}_{edge}"]
            svg.append(text(x, top+156+17*i, f"Byte {255*i} · {n} inputs", 11, muted))
    svg.append(text(axes+9, top+203, "Release after reset or signal loss", 12))
    for i, (name, label) in enumerate((("reset", "After reset"), ("missing", "After sample loss"))):
        svg.append(text(axes+9, top+224+18*i, label, 12, muted))
        svg.append(text(axes+width-16, top+224+18*i, f"{counts[name+'_held']:,} held", 12, end=True))
    svg.append(text(axes+9, top+273, f"{counts['reset_rearmed']:,} rearmed after neutral in each test", 12))
    return top+height


def title_panels(svg, verification, top, width, margin, gap):
    """Show the same three decisions per route as the interactive startup grid."""
    capacity, changes = verification["title_storage"], verification["title_changes"]
    colors = {"warn": "#efbe60", "next": "#39b873", "load": "#7abfff"}
    box = (width-2*margin-gap)//2
    step, cell = 23, 91

    def panel(x, series, name, columns, rows):
        svg.append(rectangle(x, top, box, 8*step+41, "#1b242c"))
        svg.append(text(x+12, top+21, name, 12))
        left = x+box-3*cell-9
        for j, caption in enumerate(columns):
            svg.append(text(left+j*cell+43, top+21, caption, 12, "#aec6db", center=True))
        for i, (label, steps) in enumerate(rows):
            y = top+31+step*i
            svg.append(text(x+12, y+14, label, 12, "#aec6db"))
            for j, (word, kind) in enumerate(steps):
                px = left+j*cell
                tip = escape(f"{label} · {columns[j]} · {word}")
                svg.append(f'<g data-series="title-{series}" data-storage="{kind}"><title>{tip}</title>')
                svg.append(rectangle(px, y, cell-4, step-3, colors[kind]))
                svg.append(text(px+43, y+14, word, 12, "#10161d", center=True))
                svg.append("</g>")

    notice, saved = ("Notice", "warn"), ("Saved", "load")
    labels = ("1 byte short", "800 KiB", "1 byte over", "Full disk", "4 GiB", "Freed space", "Still low")
    probes = ("boot_warning", "menu_warning", "repeat_warning")
    empty = [(label, [notice if state[k] else ("Direct", "next") for k in probes])
             for label, state in zip(labels, capacity, strict=True)]
    panel(margin, "space", "Empty slot", ("Boot", "Menu", "Back"), empty)
    svg.append(text(margin+12, top+8*step+22, "Low space means less than 800 KiB.", 11, "#aec6db"))

    rows = []
    kinds = ("Slot appears", "Slot removed", "Late removal")
    for label, row in zip(kinds, changes["mount"], strict=True):
        boot = saved if row["initial"] else notice if row["boot_warning"] else ("Empty", "next")
        rows.append((label, (boot, notice if row["menu_warning"] else saved,
                             ("Room", "load") if row["room"] else ("Select", "next"))))
    kinds = ("Earlier date", "Equal time", "Clock back", "Clock ahead", "Later time")
    times = ("Earlier", "Equal", "Later")
    outcomes = (("Menu", "warn"), ("Select", "next"), ("Start", "load"), ("Room", "load"))
    for label, row in zip(kinds, changes["clock"], strict=True):
        rows.append((label, ((times[row["start"]], "load"),
                             (times[row["finish"]], "warn" if row["notices"] else "load"),
                             outcomes[row["reached"]])))
    panel(margin+box+gap, "saved", "Saved slot and clock", ("Boot", "Menu", "Result"), rows)
    return top+8*step+45


def title_input_panels(svg, buttons, top, width, margin, gap):
    """Match the direction and face-button ordering in the title controls grid."""
    box = (width-2*margin-gap)//2
    colors = {"move": "#7abfff", "go": "#39b873", "back": "#efbe60", "stay": "#738292"}
    actions = {".": ("stay", "No action"), "N": ("go", "Choose a companion"), "C": ("go", "Continue"),
               "P": ("go", "Ask about replacement"), "M": ("move", "Change entry"), "A": ("go", "Select"),
               "R": ("move", "Move right"), "L": ("move", "Move left"), "B": ("back", "Back")}
    phases = ("released", "pressed", "repeating")
    for slot, name in enumerate(("menu", "carousel")):
        x = margin+slot*(box+gap)
        svg.append(rectangle(x, top, box, 181, "#1b242c"))
        menu = name == "menu"
        if menu:
            caption = "Select Menu"
            labels = ("New only", "+ Circle", "Continue", "+ Circle", "New Pokepi", "+ Circle")
            headings = ("Down off", "Down tap", "Down held")
            note = "Each group tries Up released, pressed and repeating."
            cell = 36
        else:
            caption = "Character select"
            labels = ("Toro", "Robo", "Usagi", "Inu", "Kaeru")
            headings = ("None", "Circle", "Cross", "Both")
            note = "Each group tries no direction, Right, Left and both."
            cell = 20
        group = len(buttons[name][0])//len(headings)
        left = x+box-cell*len(buttons[name][0])-9
        svg.append(text(x+10, top+20, caption, 12))
        for j, title in enumerate(headings):
            svg.append(text(left+(2*j+1)*group*cell//2-2, top+20, title, 11, "#aec6db", center=True))
        for i, (label, row) in enumerate(zip(labels, buttons[name], strict=True)):
            y = top+29+i*(21 if menu else 25)
            svg.append(text(x+(24 if menu and i%2 else 10), y+14, label, 12, "#aec6db"))
            for j, code in enumerate(row):
                if menu:
                    keys = f"{labels[i-i%2]} · Down {phases[j//3]} · Up {phases[j%3]}"
                    keys += " · Circle pressed" if i%2 else " · Circle released"
                else:
                    held = [b for bit, b in enumerate(("Right", "Left", "Circle", "Cross")) if j & (1<<bit)]
                    keys = label+" · "+(" + ".join(held) or "No buttons")
                kind, what = actions[code]
                size = cell-(4 if (j+1)%group==0 else 1)
                svg.append(f'<g data-series="title-{name}" data-outcome="{code}"><title>{escape(keys+" · "+what)}</title>')
                svg.append(rectangle(left+j*cell, y, size, 20 if menu else 24, colors[kind]))
                svg.append("</g>")
        svg.append(text(x+10, top+171, note, 11, "#aec6db"))
    return top+185


def replacement_panels(svg, data, top, width, margin, gap):
    """Distinguish prepared carousel inputs from a completed stay and keyboard visits."""
    box = (width-2*margin-gap)//2
    x = margin+box+gap
    actors = ("Toro", "Robo", "Usagi", "Inu", "Kaeru")
    for start in (margin, x):
        svg.append(rectangle(start, top, box, 173, "#1b242c"))

    def tile(series, tip, left, y, size, color, label=""):
        svg.append(f'<g data-series="replacement-{series}"><title>{escape(tip)}</title>')
        svg.append(rectangle(left, y, size-2, 22, color))
        if label:
            svg.append(text(left+(size-2)/2, y+15, label, 11, "#0b1720", center=True))
        svg.append("</g>")

    svg.append(text(margin+10, top+19, "Saved to", 12))
    step = (box-90)//5
    for j, name in enumerate(actors):
        svg.append(text(margin+79+(j+.5)*step, top+19, name, 11, "#aec6db", center=True))
    for i, record in enumerate(data["choices"]):
        y = top+28+24*i
        svg.append(text(margin+10, y+15, actors[i], 11))
        stamp = "{year:04}-{month:02}-{day:02}".format(**record)
        for j, name in enumerate(actors):
            tip = f"{actors[i]} to {name} · {stamp} · Full form reached confirmation"
            tile("choice", tip, margin+79+j*step, y, step,
                 "#39b873" if record["targets"] & (1<<j) else "#738292")
    svg.append(text(margin+10, top+163, "25 controlled choices across five saved profiles", 11, "#aec6db"))

    svg.append(text(x+10, top+19, "Nickname after opening the editor", 12))
    step = (box-18)//4
    for i, ((actor, length), stage) in enumerate(zip(
            data["draft"], ("Saved", "Switch", "Back", "Reopen"), strict=True)):
        note = f"{stage} · {actors[actor]} · {length} characters"
        tile("draft", note, x+10+i*step, top+28, step, "#efbe60", f"{stage} {length}")
    svg.append(text(x+10, top+66, "Characters in the draft before each cancellation", 11, "#aec6db"))
    svg.append(text(x+10, top+94, "Completed stay    Toro to Robo", 12))
    step = (box-18)//7
    labels = ("Pet", "Player", "Gender", "Date", "Sign", "Blood", "Phone")
    names = ("Nickname", "Player name", "Gender", "Birthday", "Star sign", "Blood type", "Phone")
    for i, (label, name) in enumerate(zip(labels, names, strict=True)):
        tile("field", f"{name} · Present before editing", x+10+i*step, top+103, step,
             "#7abfff" if data["fields"]["mask"] & (1<<i) else "#738292", label)
    svg.append(text(x+10, top+143, "Five player fields reviewed, then a System save", 11, "#aec6db"))
    svg.append(text(x+10, top+163, "Room restored from the new slot", 11, "#aec6db"))
    return top+177


def map_svg(data: dict) -> str:
    """Draw the implementations, acceptance checks and code inventory in one tile map."""
    features, verification, code = data["groups"], data["verification"], data["code"]
    feature_colors = {"basic": "#39b873", "exact": "#7abfff", "missing": "#738292"}
    check_colors = {"passed": "#39b873", "blocked": "#738292",
                    "failed": "#fa7687", "unverified": "#efbe60"}
    code_colors = {"tested": "#39b873", "present": "#efbe60", "absent": "#738292", "file": "#629bce"}
    width, gap, margin = 930, 9, 14
    progress = data["progress"]
    source = "Needs recheck" if progress["stale"] else (
        f"Source {progress['revision'][:10]}  ·  Run {progress['record'][:10]}")
    svg = [text(margin, 25, "Native port map", 19),
           text(width - margin, 24, "Windows x64 Release  ·  " + source, 12, "#aec6db", end=True)]

    def section(y, heading, legend):
        svg.append(text(margin, y, heading, 15))
        for x, (color, label) in enumerate(legend):
            left = margin + x * min(218, (width - 2*margin)//len(legend))
            svg.extend((rectangle(left, y + 10, 9, 9, color), text(left + 14, y + 18, label, 11)))
        return y + 27

    def panels(groups, colors, columns, top, cell, layer):
        available = width - 2 * margin
        box = (available - (columns - 1) * gap) // columns
        row_size = (box - 15) // (cell + 2)
        for row in range(0, len(groups), columns):
            chunk = groups[row:row + columns]
            rows = max((len(items) + row_size - 1) // row_size for _, _, items in chunk)
            height = 34 + rows * (cell + 2)
            for col, (name, count, items) in enumerate(chunk):
                x = margin + col * (box + gap)
                svg.extend((rectangle(x, top, box, height, "#1b242c"),
                            text(x + 8, top + 17, name, 12),
                            text(x + box - 8, top + 17, count, 11, "#a9bdce", end=True)))
                for i, (name, state) in enumerate(items):
                    square = rectangle(x + 8 + i % row_size * (cell + 2),
                                       top + 24 + i // row_size * (cell + 2), cell, cell, colors[state])
                    svg.append(f'<g data-layer="{layer}" data-status="{state}">'
                               f'<title>{escape(name)}</title>{square}</g>')
            top += height + gap
        return top

    implemented, exact, features_total = (progress[key] for key in ("implemented", "exact", "features"))
    feature_title = f"Implementations · {implemented}/{features_total} basic or better · {exact}/{features_total} byte-exact"
    top = section(48, feature_title, (
        (feature_colors["basic"], "Basic"), (feature_colors["exact"], "Byte-exact"),
        (feature_colors["missing"], "Missing"),
    ))
    feature_panels = []
    for group in features:
        items = [(item["title"], item["status"]) for item in group["items"]]
        count = sum(state != "missing" for _, state in items)
        feature_panels.append((group["name"], f"{count}/{len(items)}", items))
    top = panels(feature_panels, feature_colors, 4, top, 13, "implementation")

    count_text = "needs recheck" if progress["stale"] else f'{progress["passed"]}/{progress["checks"]} passed'
    top = section(top + 11, f'Windows requirements · {count_text}', (
        (check_colors["passed"], "Passed"), (check_colors["blocked"], "Open requirement"),
        (check_colors["failed"], "Test failed"), (check_colors["unverified"], "Needs recheck"),
    ))
    states = verification["states"]
    check_panels = []
    for module in verification["modules"]:
        items = [(part["title"], states[part["id"]]) for part in module["parts"]]
        count = sum(state == "passed" for _, state in items)
        check_panels.append((module["title"], f"{count}/{len(items)}", items))
    top = panels(check_panels, check_colors, 3, top, 13, "acceptance")

    layout, results = verification["layout"], verification["tests"]
    tests = "needs recheck" if progress["stale"] else f'{progress["test_passes"]}/{progress["tests"]} passed'
    svg.append(text(margin, top + 11, f"Release tests · {tests} · local inputs, silent and headless", 15))
    top += 20
    step = 18
    available = width - 2 * margin
    height = 15 + (1 + len(layout["actors"])) * step
    def test_cells(names, left, y, pitch, size):
        for i, name in enumerate(names):
            state = results[name]
            rect = rectangle(left + pitch * i, y, size, size, check_colors[state])
            svg.append(f'<g data-layer="test" data-status="{state}"><title>{escape(name)} · {state}</title>{rect}</g>')

    # Split the matrix into balanced bands. Repeat the companion names so
    # each route stays readable at the README's normal display width.
    labels = layout["columns"]
    bands = (len(labels) + 17) // 18
    band_size = (len(labels) + bands - 1) // bands
    for row in layout["actors"]:
        if len(row["tests"]) != len(labels):
            raise ValueError(f'Incomplete test matrix for {row["title"]}')
    for offset in range(0, len(labels), band_size):
        svg.append(rectangle(margin, top, available, height, "#1b242c"))
        chunk = labels[offset:offset + band_size]
        widths = [max(4, len(label)) * 6 + 9 for label in chunk]
        scale = (available - 51) / sum(widths)
        left, centers = margin + 49, []
        for column, weight in zip(chunk, widths, strict=True):
            centers.append(round(left + weight * scale / 2))
            svg.append(text(centers[-1], top + 16, column, 12, "#aec6db", center=True))
            left += weight * scale
        for i, row in enumerate(layout["actors"]):
            y = top + 24 + i * step
            svg.append(text(margin + 8, y + 11, row["title"], 12))
            for name, center in zip(row["tests"][offset:offset + band_size], centers, strict=True):
                test_cells([name], center - 6, y, 0, 13)
        top += height + gap
    # Let the actor matrix use the full width. Keep the smaller test groups
    # on their own row with the same heading and tile spacing as the panels.
    groups = len(layout["other"])
    panel_width = (available - gap * (groups - 1)) // groups
    columns = (panel_width - 16) // 11
    lines = max((len(row["tests"]) + columns - 1) // columns for row in layout["other"])
    height = 30 + lines * 11
    for i, row in enumerate(layout["other"]):
        x = margin + i * (panel_width + gap)
        edge = width - margin if i == groups - 1 else x + panel_width
        svg.append(rectangle(x, top, edge - x, height, "#1b242c"))
        n = len(row["tests"])
        passed = sum(results[t] == "passed" for t in row["tests"])
        svg.append(text(x + 8, top + 16, row["title"], 12))
        svg.append(text(edge - 8, top + 16, f"{passed}/{n}", 11, "#aec6db", end=True))
        for offset in range(0, n, columns):
            test_cells(row["tests"][offset:offset + columns], x + 8,
                       top + 23 + (offset // columns) * 11, 11, 9)
    top += height + gap

    top = section(top + 11, f'Code links · {progress["linked"]}/{progress["commands"]} IDs · '
                  f'{progress["controllers"]}/{progress["selectors"]} GAME controllers tested', (
        (code_colors["tested"], "Tested controller"), (code_colors["present"], "Direct branch"),
        (code_colors["absent"], "No verified link"), (code_colors["file"], "Windows source file"),
    ))
    commands, files = [], []
    for group in code["groups"]:
        name = group["title"]
        if group["kind"] == "files":
            items = [(item["source"], "file") for item in group["items"]]
            files.append((name, str(len(items)), items))
        else:
            items = [(item["label"] + (" · " + item["title"] if "title" in item else ""), item["state"])
                     for item in group["items"]]
            count = sum(state != "absent" for _, state in items)
            label = f"{count}/{len(items)}"
            commands.append((name, label, items))
    top = panels(commands, code_colors, 3, top, 8, "dispatch")
    bottom = panels(files, code_colors, 4, top, 7, "file")
    # Detailed results are independent of the implementation badge. A stale
    # run must never inherit the previous distribution of visits.
    questions = verification.get("questions")
    programs = verification.get("programs")
    if verification.get("controller") and not progress["stale"]:
        counts = verification["run"]["tests"]["controller-input"]["observations"]
        heading = f"Windows controller input    {counts['windows_masks']:,} values · {counts['chords']:,} game combinations"
        top = section(bottom+18, heading, (("#39b873", "Game button combination"),
                                         ("#84bdc8", "Left stick output byte")))
        bottom = draw_controller(svg, margin, top, counts, verification["controller"]["buttons"],
                                 verification["controller"]["keys"])
        caption = (f"Each green square covers {counts['aliases']} Windows controller values and one keyboard combination. "
                   "Physical controller testing is separate.")
        svg.append(text(margin, bottom+16, caption, 12, "#aec6db"))
        bottom += 27
    if verification.get("holds") and not progress["stale"]:
        rows = verification["holds"]
        palette = (("#39b873", "First update"), ("#84bdc8", "Second update"), ("#ce99ec", "Updates 3 to 10"))
        total = sum(len(row["ticks"]) for row in rows)
        top = section(bottom+18, f"Held arrows    {len(rows)} setups · {total:,} transitions", palette)
        panel = (width-2*margin-gap)//2
        for offset, title in ((0, "Room menu layouts"), (1, "Lists, settings and pages")):
            left = margin+offset*(panel+gap)
            group = [r for r in rows if (r["screen"] == "menu") == (offset == 0)]
            height = 37+len(group)*16
            svg.extend((rectangle(left, top, panel, height, "#1b242c"), text(left+7, top+18, title, 11)))
            grid_x = left+142
            for n in (1, 6, 11, 16, 21, 26, 31, 37):
                svg.append(text(grid_x+8*(n-1)+3, top+18, str(n), 11, "#aec6db", center=True))
            strokes = [[], [], []]
            for i, row in enumerate(group):
                y = top+35+i*16
                svg.append(text(left+7, y+4, row["label"], 11))
                svg.append(text(left+125, y+4, row["direction"], 10, "#aec6db", end=True))
                for j, tick in enumerate(row["ticks"]):
                    strokes[min(tick, 3)-1].append(f"M{grid_x+j*8} {y}.5h7")
            for paths, (ink, label) in zip(strokes, palette):
                if paths:
                    svg.append(f'<path data-series="holds" data-count="{len(paths)}" stroke="{ink}" '
                               f'stroke-width="7" fill="none" shape-rendering="crispEdges" d="{"".join(paths)}">'
                               f'<title>{title} · {len(paths)} · {label}</title></path>')
        bottom = top+height+17
        svg.append(text(margin, bottom, "Columns show how long the arrow was held before entry. "
                        "Colors show when the cursor or page first moved after control returned.", 12, "#aec6db"))
        bottom += 11
    if verification.get("title_storage") and verification.get("title_changes") and not progress["stale"]:
        changes = verification["title_changes"]
        count = len(verification["title_storage"])+len(changes["mount"])+len(changes["clock"])
        legend = (("#39b873", "Direct"), ("#efbe60", "Confirm notice"), ("#7abfff", "Saved profile"))
        top = section(bottom+18, f"Starting a game    {count} routes · {count*3} decisions", legend)
        bottom = title_panels(svg, verification, top, width, margin, gap)
    if verification.get("title_buttons") and not progress["stale"]:
        buttons = verification["title_buttons"]
        count = sum(len(row) for rows in buttons.values() for row in rows)
        legend = (("#39b873", "Confirm"), ("#7abfff", "Move"), ("#efbe60", "Back"), ("#738292", "No action"))
        top = section(bottom+18, f"Title controls    {count} combinations", legend)
        bottom = title_input_panels(svg, buttons, top, width, margin, gap)
    if verification.get("title_replacement") and not progress["stale"]:
        legend = (("#39b873", "Form ready"), ("#efbe60", "Nickname length"), ("#7abfff", "Populated row"))
        top = section(bottom+18, "Replacing a companion", legend)
        bottom = replacement_panels(svg, verification["title_replacement"], top, width, margin, gap)
    if verification.get("menu_dispatch") and not progress["stale"]:
        slots = verification["menu_dispatch"]
        sent = sum(not r["skip"] for r in slots)
        palette = {"now": ("#39b873", "On close"), "next": ("#84bdc8", "Next step"),
                   "skip": ("#586676", "Unavailable in this setup")}
        heading = f"Room menu commands    {sent} sent · {len(slots)-sent} unavailable"
        top = section(bottom+18, heading, palette.values())
        step = 25
        first = top+39
        svg.append(rectangle(margin, top, width-2*margin, 8*step+46, "#1b242c"))
        for offset, label in ((12, "Location"), (91, "Past profile"), (190, "Storage")):
            svg.append(text(margin+offset, top+29, label, 12))
        for index in range(8):
            for offset, value in ((12, "Away" if index & 1 else "Home"),
                                  (91, "Yes" if index & 2 else "No"),
                                  (190, "Yes" if index & 4 else "No")):
                svg.append(text(margin+offset, first+index*step+16, value, 12, "#aec6db"))
        left = margin+255
        for offset, title in ((0, "Full menu"), (8, "Restricted menu")):
            block = [s for s in slots if offset <= s["flags"] < offset+8]
            columns = [s["result"] for s in block if s["flags"] == offset]
            total = sum(not s["skip"] for s in block)
            svg.append(text(left, top+14, f"{title} · {total} sent", 12))
            for i, code in enumerate(columns):
                svg.append(text(left+i*step+12, top+31, str(code), 11, "#aec6db", center=True))
            strokes = {key: [] for key in palette}
            for item in block:
                x = left+columns.index(item["result"])*step
                y = first+(item["flags"]-offset)*step+12
                key = "skip" if item["skip"] else "next" if item["step"] == 2 else "now"
                strokes[key].append(f"M{x} {y}h24")
            for key, items in strokes.items():
                if items:
                    ink, label = palette[key]
                    svg.append(f'<path data-series="menus" data-count="{len(items)}" stroke="{ink}" '
                               f'stroke-width="24" fill="none" d="{"".join(items)}">'
                               f'<title>{title} · {len(items)} · {label}</title></path>')
            left += len(columns)*step+24
        bottom = first+step*8+23
        caption = "Column numbers are menu results. Green and blue squares trace the input event to its receiving controller."
        svg.append(text(margin, bottom, caption, 12, "#aec6db"))
        bottom += 11
    if verification.get("selection_focus") and not progress["stale"]:
        controls = verification["selection_focus"]
        legend = (("#39b873", "Control"), ("#7abfff", "Word notebook"))
        top = section(bottom+18, f"Menu focus and input    {len(controls)} / 11 tests passed", legend)
        tile = (width-2*margin)//11
        for i, check in enumerate(controls):
            rows = check["rows"]
            item = rows[0]
            kind = check["kind"]
            if kind == "memo":
                label = ("Toro", "Robo", "Usagi", "Inu", "Kaeru")[item["actor"]]
                value = f"{item['probes']:,} checks"
            elif kind == "lesson":
                label, value = "Lesson", f"{item['probes']} checks"
            elif kind == "keyboard":
                label, value = "Keyboard", f"{item['boards']} boards"
            elif kind == "gift":
                label, value = "Offer", f"Slot {item['selected']}"
            elif kind == "archive":
                label, value = "Archive", f"Slot {item['slot']}"
            elif kind == "draft":
                label, value = "Profile", f"To row {item['down']+1}"
            elif kind == "options":
                label, value = "Apply", "Held "+" / ".join(str(r["held"]) for r in rows)
            else:
                raise ValueError(f"Unknown control {kind}")
            x = margin+tile*i
            svg.append(f'<g data-series="focus"><title>{escape(check["name"])}</title>')
            svg.append(rectangle(x, top+4, tile-3, 44, legend[int(kind == "memo")][0]))
            for y, line in ((21, label), (40, value)):
                svg.append(text(x+(tile-3)/2, top+y, line, 12, "#0b1720", center=True))
            svg.append("</g>")
        svg.append(text(margin, top+67, "Apply checks two hold timings. Each notebook tests wraps and repeats in a list of 437 words.", 12, "#aec6db"))
        bottom = top+78
    if verification.get("actor_commands") and not progress["stale"]:
        from native_verification import actor_cells
        plan = verification["run"]["tests"]["game-motion-source"]["observations"]
        names = ("Toro", "Robo", "Usagi", "Inu", "Kaeru", "Kuro")
        grid = {name: actor_cells(plan, actor, False) for actor, name in enumerate(names)}
        requests = sum(row["requests"] for row in verification["actor_commands"])
        slots = sum(map(len, grid.values()))
        palette = {"D": ("#39b873", "Return"), "R": ("#70d9bf", "Repeat"),
                   "T": ("#7abfff", "Transfer"), "N": ("#efbe60", "No-op"),
                   "L": ("#ce99ec", "Pose slot"), ".": ("#7b8998", "Source only"),
                   "E": ("#374457", "Empty"), "G": ("#ff8468", "Empty loop")}
        palette = {m: v for m, v in palette.items() if any(m in s for s in grid.values())}
        refused = sum(row.get("guarded", 0) for row in verification["actor_commands"])
        results = f"{requests:,} admitted    ·    {refused:,} refused" if refused else f"{requests:,} requests tested"
        label = f"Actor commands    {results}    ·    {slots:,} source positions"
        top = section(bottom+18, label, palette.values())
        bottom = dense_panels(svg, margin, top, width-2*margin, gap, grid, palette, 5, "motion")
        explanation = ("Empty loops are refused before they can replace the current action." if refused else
                       "A source-only entry is absent from that model’s package.")
        svg.append(text(margin, bottom+10, "One square per ASC entry. Tests request commands directly. " +
                        explanation, 12, "#aec6db"))
        bottom += 19
    if verification.get("activities") and not progress["stale"]:
        rows = verification["activities"]
        grid = {name: "".join("S" if setup < 0 else "P" if setup == 306 else "W" if setup else "R"
                              for _, _, setup in rows[name]["rows"])
                for name in ("Toro", "Robo", "Usagi", "Inu", "Kaeru")}
        cells = "".join(grid.values())
        palette = {"R": ("#39b873", "From idle"), "P": ("#84bdc8", "After sitting"),
                   "W": ("#ce99ec", "After a walk"), "S": ("#efbe60", "Separate checks")}
        legend = [(color, f"{label}  {cells.count(kind):,}") for kind, (color, label) in palette.items()]
        label = f"Scene activities    {len(cells)-cells.count('S'):,} linked / {len(cells):,} rows"
        top = section(bottom+18, label, legend)
        bottom = dense_panels(svg, margin, top, width-2*margin, gap, grid, palette, 5, "activities")
        svg.append(text(margin, bottom+10, "One square per source row. Amber marks separate tests of selection and motion. "
                        "These rows require previous activity 62.", 12, "#aec6db"))
        bottom += 19
        # A previous walk can put a companion beyond turning distance.
        # Distinguish that change even when both cases finish normally.
        paths = {}
        for name in grid:
            marks = []
            for trace in rows[name]["paths"]:
                base, after = trace[:3], trace[3:]
                if after and after != base:
                    marks.append("C")
                elif len(set(base)) > 1:
                    marks.append("M")
                else:
                    marks.append(base[0])
            paths[name] = "".join(marks)
        cells = "".join(paths.values())
        palette = {"T": ("#70d9bf", "Turn in place"), "W": ("#39b873", "Straight walk"),
                   "D": ("#7abfff", "Detour"), "C": ("#ce99ec", "Changed after a walk"),
                   "M": ("#efbe60", "Varies by background")}
        legend = [(color, f"{label}  {cells.count(kind):,}")
                  for kind, (color, label) in palette.items() if kind in cells]
        checks = sum(len(trace) for bank in rows.values() for trace in bank["paths"])
        label = f"Conversation approach    {checks:,} paths    ·    {len(cells):,} rows"
        top = section(bottom+18, label, legend)
        bottom = dense_panels(svg, margin, top, width-2*margin, gap, paths, palette, 5, "approach")
        svg.append(text(margin, bottom+10, "Same order as the activity tables. Purple marks a change from turning in place to walking "
                        "after a previous command.", 12, "#aec6db"))
        bottom += 19
        if all(bank.get("moods") for bank in rows.values()):
            def difference(trials):
                if len(trials) == 1:
                    return "one"
                ready = len({v[1] for v in trials}) > 1
                approach = len({v[2] for v in trials}) > 1
                if ready and approach:
                    return "both"
                return "ready" if ready else "approach" if approach else "same"

            times = {actor: [difference(t) for t in rows[actor]["moods"]] for actor in grid}
            palette = {"one": ("#84bdc8", "One mood"), "same": ("#39b873", "Same times"),
                       "ready": ("#7abfff", "Ready only"), "approach": ("#efbe60", "Approach only"),
                       "both": ("#ce99ec", "Both change")}
            cells = [v for actor in times.values() for v in actor]
            legend = [(color, f"{label}  {cells.count(kind):,}") for kind, (color, label) in palette.items()]
            total = sum(len(t) for bank in rows.values() for t in bank["moods"])
            top = section(bottom+18, f"Timing by mood    {total:,} trials    ·    {len(cells):,} rows", legend)
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, times, palette, 5, "mood-times")
            svg.append(text(margin, bottom+10, "Counts show rows with multiple moods. Colours show which times changed. "
                            "Open a row on the map for times in updates.", 12, "#aec6db"))
            bottom += 19
        if all(len(bank.get("cameras", ())) == 20 for bank in rows.values()):
            palette = {"N": ("#39b873", "Within limits"), "W": ("#7abfff", "West only"),
                       "E": ("#efbe60", "East only"), "B": ("#ce99ec", "Both sides")}
            for prefix, title, series in (("", "Wide", "wide-limit"), ("follow_", "Follow", "follow-limit")):
                marks, outside, updates = {}, 0, 0
                for actor in grid:
                    marks[actor] = ""
                    for sample in rows[actor]["cameras"]:
                        west, east = sample[prefix+"west"], sample[prefix+"east"]
                        outside += west + east
                        updates += sample["updates"]
                        marks[actor] += "NWEB"[bool(west) + 2*bool(east)]
                cells = "".join(marks.values())
                legend = [(color, f"{label}  {cells.count(kind)}") for kind, (color, label) in palette.items()]
                label = f"{title} camera limits    {outside:,} / {updates:,} updates"
                top = section(bottom+18, label, legend)
                bottom = dense_panels(svg, margin, top, width-2*margin, gap, marks, palette, 16, series)
            note = "Scenes 0–19 per companion. A colour shows which limits the actor passed. Totals count updates beyond either limit."
            svg.append(text(margin, bottom+10, note, 12, "#aec6db"))
            bottom += 19
            if all("framing" in t for bank in rows.values() for t in bank["cameras"]):
                palette = {"N": ("#39b873", "Unchanged"), "W": ("#ce99ec", "Wide only"),
                           "F": ("#7abfff", "Follow only"), "B": ("#efbe60", "Both")}
                marks = {}
                wide_moves, follow_moves = 0, 0
                clearance = []
                for actor in grid:
                    marks[actor] = ""
                    for sample in rows[actor]["cameras"]:
                        frame = sample["framing"]
                        wide_moves += frame["wide_moves"]
                        follow_moves += frame["follow_moves"]
                        marks[actor] += "NWFB"[bool(frame["wide_moves"]) + 2*bool(frame["follow_moves"])]
                        for mode in ("wide", "follow"):
                            if mode in frame:
                                clearance.append(479 - frame[mode]["right"])
                cells = "".join(marks.values())
                legend = [(color, f"{label}  {cells.count(kind)}")
                          for kind, (color, label) in palette.items() if kind in cells]
                label = f"Windows framing    Wide  {wide_moves:,}    Follow  {follow_moves:,}"
                top = section(bottom+18, label, legend)
                bottom = dense_panels(svg, margin, top, width-2*margin, gap, marks, palette, 16, "walk-frame")
                note = ("Scenes 0–19. Colour shows which cameras adjusted. "
                        f"{len(clearance)} endpoint frames in scenes 13 and 17 kept at least {min(clearance)} px on the right.")
                svg.append(text(margin, bottom+10, note, 12, "#aec6db"))
                bottom += 19
                views = [(s, lens) for s in (13, 17) for lens in ("wide", "follow")]
                if all("greeting" in rows[a]["cameras"][s]["framing"][lens] for a in grid for s, lens in views):
                    palette = {"C": ("#39b873", "Already clear"), "F": ("#efbe60", "Overlap fixed"),
                               "R": ("#7abfff", "Restored")}
                    marks, gaps = {}, []
                    for actor in grid:
                        marks[actor] = ""
                        for s, lens in views:
                            endpoint = rows[actor]["cameras"][s]["framing"][lens]
                            speech = endpoint["greeting"]
                            gaps.append(endpoint["left"]-speech["right"]-1)
                            marks[actor] += "R" if not speech["old_pixels"] else "F" if speech["old_cover"] else "C"
                    cells = "".join(marks.values())
                    legend = [(color, f"{label}  {cells.count(kind)}")
                              for kind, (color, label) in palette.items() if kind in cells]
                    label = f"Greeting clearance    {len(cells)} views"
                    top = section(bottom+18, label, legend)
                    bottom = dense_panels(svg, margin, top, width-2*margin, gap, marks, palette, 32, "greet-gap")
                    note = (f"Scenes 13 and 17, wide then follow. The greeting and its tail leave "
                            f"at least {min(gaps)} px beside the actor. Colour compares the earlier placement.")
                    svg.append(text(margin, bottom+10, note, 12, "#aec6db"))
                    bottom += 19
            if all("poses" in t and all(v in t["poses"] for v in ("wide", "follow"))
                   for bank in rows.values() for t in bank["cameras"]):
                palette = {"N": ("#39b873", "Already inside"), "F": ("#efbe60", "Needed framing")}
                for lens, name in (("wide", "Wide"), ("follow", "Follow")):
                    marks, lost = {}, 0
                    for actor in grid:
                        counts = [t["poses"][lens]["outside"] for t in rows[actor]["cameras"]]
                        lost += sum(counts)
                        marks[actor] = "".join("F" if n else "N" for n in counts)
                    cells = "".join(marks.values())
                    legend = [(color, f"{label}  {cells.count(kind)}")
                              for kind, (color, label) in palette.items()]
                    title = f"{name} full pose    {lost:,} px outside before"
                    top = section(bottom+18, title, legend)
                    bottom = dense_panels(svg, margin, top, width-2*margin, gap, marks, palette, 16, "pose-"+lens)
                note = ("One near pose per scene and companion. Gold marks vertical cuts in the earlier Windows view. "
                        "Both views now fit the sampled poses.")
                svg.append(text(margin, bottom+10, note, 12, "#aec6db"))
                bottom += 19
            if all("sides" in t and all(v in t["sides"] for v in ("wide", "follow"))
                   for bank in rows.values() for t in bank["cameras"]):
                palette = {"N": ("#39b873", "Inside"), "A": ("#7abfff", "Adjusted"), "F": ("#efbe60", "Cut before")}
                for lens, name in (("wide", "Wide"), ("follow", "Follow")):
                    marks, clipped, samples = {}, 0, 0
                    for actor in grid:
                        marks[actor] = ""
                        for item in rows[actor]["cameras"]:
                            s = item["sides"][lens]
                            clipped += s["clipped"]
                            samples += s["samples"]
                            marks[actor] += "F" if s["clipped"] else "A" if s["adjusted"] else "N"
                    cells = "".join(marks.values())
                    legend = [(color, f"{label}  {cells.count(kind)}")
                              for kind, (color, label) in palette.items() if kind in cells]
                    title = f"{name} side edges    {clipped:,} of {samples:,} samples cut before"
                    top = section(bottom+18, title, legend)
                    bottom = dense_panels(svg, margin, top, width-2*margin, gap, marks, palette, 16, "side-"+lens)
                note = ("One tile per scene. All sampled layers fit horizontally. Blue means the camera moved without "
                        "a measured cut in the earlier view.")
                svg.append(text(margin, bottom+10, note, 12, "#aec6db"))
                bottom += 19
            if all("speech" in t and all(v in t["speech"] for v in ("wide", "follow"))
                   for bank in rows.values() for t in bank["cameras"]):
                palette = {"N": ("#39b873", "Clear"), "A": ("#7abfff", "Moved"), "F": ("#efbe60", "Overlap before")}
                for lens, name in (("wide", "Wide"), ("follow", "Follow")):
                    marks, overlap, samples = {}, 0, 0
                    for actor in grid:
                        marks[actor] = ""
                        for item in rows[actor]["cameras"]:
                            s = item["speech"][lens]
                            overlap += s["overlap"]
                            samples += s["frames"]
                            marks[actor] += "F" if s["overlap"] else "A" if s["adjusted"] else "N"
                    cells = "".join(marks.values())
                    legend = [(color, f"{label}  {cells.count(kind)}")
                              for kind, (color, label) in palette.items() if kind in cells]
                    title = f"{name} greetings    {overlap:,} of {samples:,} overlaps before"
                    top = section(bottom+18, title, legend)
                    bottom = dense_panels(svg, margin, top, width-2*margin, gap, marks, palette, 16, "speech-"+lens)
                note = ("One tile per scene and companion. All panels stayed clear. Each activity contributes "
                        "31 frames in each camera mode.")
                svg.append(text(margin, bottom+10, note, 12, "#aec6db"))
                bottom += 19
            if all("dialogue" in t for bank in rows.values() for t in bank["cameras"]):
                palette = {"N": ("#39b873", "Clear"), "A": ("#7abfff", "Reframed"),
                           "F": ("#efbe60", "Covered or cut before")}
                marks, overlap, clips, samples = {}, 0, 0, 0
                for actor in grid:
                    marks[actor] = ""
                    for item in rows[actor]["cameras"]:
                        d = item["dialogue"]
                        overlap += d["overlap"]
                        clips += d["clipped"]
                        samples += d["walks"]
                        marks[actor] += ("F" if d["overlap"] or d["clipped"] else
                                         "A" if d["pan"] or d["lift"] else "N")
                cells = "".join(marks.values())
                legend = [(color, f"{label}  {cells.count(kind)}")
                          for kind, (color, label) in palette.items() if kind in cells]
                title = f"Dialogue    {samples:,} poses    {overlap:,} overlaps and {clips:,} edge hits before"
                top = section(bottom+18, title, legend)
                bottom = dense_panels(svg, margin, top, width-2*margin, gap, marks, palette, 16, "dialogue")
                note = ("One ready pose per activity in a close view. The actor now clears both the screen edge "
                        "and the four-line panel in every sample.")
                svg.append(text(margin, bottom+10, note, 12, "#aec6db"))
                bottom += 19
    if verification.get("run") and not progress["stale"]:
        from native_verification import attention_contacts
        contacts = attention_contacts(verification["run"]["tests"], current=False)
        if contacts:
            palette = {"T": ("#39b873", "Turn"), "W": ("#7abfff", "Walk over"), "D": ("#ce99ec", "Direct turn")}
            actions = {}
            for actor, routes in contacts.items():
                actions[actor] = "".join(
                    "W" if walk >> i & 1 else "T" if shown >> i & 1 else "D"
                    for shown, walk, _ in routes.values() for i in range(15))
            count = sum(map(len, actions.values()))
            top = section(bottom+18, f"Calling a companion    {count} movement requests", palette.values())
            # Fit one row per route, with the same 15 states in each.
            spacing = (width-2*margin-5*(15*10+12))//4
            bottom = dense_panels(svg, margin, top, width-2*margin, spacing, actions, palette, 10, "attention")
            caption = "Rows show talks and lessons at home, then on the roof. Each cell checks the movement requested after a region check."
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
        from native_verification import posture_results
        poses = posture_results(verification["run"]["tests"], current=False)
        if poses:
            palette = {"W": ("#efbe60", "Wait"), "R": ("#7abfff", "Return"),
                       "A": ("#39b873", "Start animation"), "D": ("#ce99ec", "Arrive and change pose")}
            cases = {}
            for title, target in (("Any", 0), ("Stand", 1), ("Sit", 3), ("Lie", 7)):
                cases[title] = "".join(
                    "W" if value == 0 else "R" if value == 1 else "A"
                    for pose in range(8) for mood in (0, 5)
                    for value in (poses[f"pose_{pose}_{target}_{mood}"],))
            decisions = sum(map(len, cases.values()))
            for label, goal in (("Walk + sit", 3), ("Walk + lie", 7)):
                cases[label] = "".join("D" for key in poses if key.endswith(f"_walk_to_{goal}"))
            walks = sum(map(len, cases.values())) - decisions
            top = section(bottom+18, f"Changing pose    {decisions} choices · {walks} walks", palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, cases, palette, 8, "posture")
            caption = "For each target, read the starting poses from 0 to 7, with moods 0 and 5 in each pair. The walks cover all five companions."
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
    if verification.get("motion_sounds") and not progress["stale"]:
        from native_verification import cue_cells, cue_key_counts, cue_roles
        tests = verification["run"]["tests"]
        plan = tests["game-motion-source"]["observations"]
        hits = tests["game-actor-commands"]["observations"]
        player = tests["game-effect-voices"]["observations"]
        grid = {}
        for actor, name in enumerate(("Toro", "Robo", "Usagi", "Inu", "Kaeru", "Kuro")):
            source = cue_cells(plan, actor, "plan")
            tracks = {role: cue_cells(hits, actor, role) for role in cue_roles(actor)}
            marks, _ = cue_key_counts(source, tracks)
            grid[name] = marks.translate(str.maketrans("67", "MM"))
        total = sum(map(len, grid.values()))
        counted = sum(row["playable"]-row["missed"] for row in verification["motion_sounds"])
        palette = {"B": ("#39b873", "Command"), "G": ("#7abfff", "Gait"),
                   "T": ("#ce99ec", "Interruption"), "A": ("#70d9bf", "Guest walk"),
                   "X": ("#efbe60", "Past end"), "S": ("#7b8998", "Unpackaged"),
                   "U": ("#465365", "No ASC name")}
        if any("M" in marks for marks in grid.values()):
            palette["M"] = ("#ff8468", "Untested")
        palette = {m: v for m, v in palette.items() if any(m in s for s in grid.values())}
        label = f"Motion sounds    {counted:,} triggered    ·    {total:,} source positions"
        top = section(bottom+18, label, palette.values())
        bottom = dense_panels(svg, margin, top, width-2*margin, gap, grid, palette, 6, "cue")
        svg.append(text(margin, bottom+10,
                        f"Silent playback    {player['cue_events']:,} events    ·    {player['cue_started']:,} clip starts"
                        f"    ·    {player['cue_missing']:,} without a sample    ·    {player['cue_peak']} simultaneous voices",
                        12, "#aec6db"))
        bottom += 19
    if verification.get("run") and not progress["stale"]:
        track = verification["run"]["tests"].get("game-music-rotation", {})
        obs = track.get("observations", {})
        if track.get("state") == "passed" and "timed_pick_6_0" in obs:
            grid = {}
            for period, first, end in (("Morning", 6, 9), ("Daytime", 9, 15),
                                       ("Evening", 15, 18), ("Night", 18, 25)):
                grid[period] = "".join(
                    "A" if obs[f"timed_pick_{old}_{draw}"] == first + draw else "B"
                    for old in range(first, end) for draw in range(end-first-1))
            palette = {"A": ("#39b873", "Direct pick"), "B": ("#7abfff", "Skipped current track")}
            label = f"Room music    {obs['timed_draws']} draws    ·    {obs['timed_pairs']} track pairs"
            top = section(bottom+18, label, palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, grid, palette, 12, "rotation")
            note = (f"Every draw reached the next loop. During the changes, {obs['timed_effects']} effects and "
                    f"{obs['timed_character']} character sounds finished in the silent test.")
            svg.append(text(margin, bottom+10, note, 12, "#aec6db"))
            bottom += 19
            if "timed_trip_scene" in obs:
                route = (f"Menu track {obs['timed_trip_rotation']}    ·    Scene {obs['timed_trip_scene']} "
                         f"track {obs['timed_trip_away']}    ·    Back home on track {obs['timed_trip_home']}.  "
                         "The test checked the music cursor on every update.")
                svg.append(text(margin, bottom+10, route, 12, "#aec6db"))
                bottom += 19
        guest_grid = {}
        for actor in ("Toro", "Robo", "Usagi", "Inu", "Kaeru"):
            item = verification["run"]["tests"].get(f"game-{actor.lower()}-guest-topics", {})
            fields = item.get("observations", {})
            if (item.get("state") == "passed" and fields.get("guest_book_friends") == 99
                    and fields.get("guest_birthday_exits") == 5 and fields.get("guest_birthday_greetings") == 2
                    and fields.get("guest_birthday_duplicates") == 0 and fields.get("guest_note_pairs") == 4
                    and fields.get("guest_note_repeats") == 0):
                # December 31, first minute, repeat, last minute, January 2.
                guest_grid[actor] = ("A" * fields["guest_delivery_returns"] +
                                     "B" * fields["guest_book_full_cases"] +
                                     "C" * fields["guest_book_replacements"] + "EDEDE" +
                                     "F" * fields["guest_note_pairs"])
        if len(guest_grid) == 5:
            palette = {"A": ("#39b873", "Reply"), "B": ("#7abfff", "Full book"),
                       "C": ("#ce99ec", "Refill"), "D": ("#f2c66b", "Birthday"),
                       "E": ("#84bdc8", "Farewell"), "F": ("#f6ae86", "Secret")}
            paths = sum(map(len, guest_grid.values()))
            top = section(bottom+18, f"Local guest visits    {paths} outcomes", palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, guest_grid, palette, 8, "guest")
            caption = ("Each row follows four replies, two full-book choices, three refills, "
                       "five birthday checks and four answers to a secret.")
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
        from native_verification import invitation_results
        reports = invitation_results(verification["run"]["tests"], current=False)
        if len(reports) == 5 and all(len(pair) == 2 for pair in reports.values()):
            palette = {"R": ("#39b873", "Return to room"), "G": ("#7abfff", "New gift"),
                       "P": ("#efbe60", "Already claimed"), "S": ("#ce99ec", "Saved word after restart")}
            labels = {}
            # Use the same order as the four tables under Local guest visits.
            for actor, pair in reports.items():
                fields = pair["topics"]
                cells = []
                for i in (0, 1, 2, 15, 16, 17, 18, *range(3, 15), *range(19, 23)):
                    cells.append("P" if fields[f"recap_{i}_previous"] else
                                 "G" if fields[f"recap_{i}_marker"] else "R")
                labels[actor] = "".join(cells) + "S"
            restarts = len(labels)
            gifts = sum(row.count("G") for row in labels.values())
            choices = sum(map(len, labels.values())) - restarts
            top = section(bottom+18, f"Back to the player    {choices} cases · {gifts} gifts · {restarts} restarts", palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, labels, palette, 6, "recap")
            caption = ("Each row covers single guests, gift thresholds, prior rewards and pairs of visitors. "
                       "The last cell follows a word through a restart.")
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
        from native_verification import directed_questions
        addressed = directed_questions(verification["run"]["tests"], current=False)
        if addressed:
            from native_code_inventory import ACTORS
            palette = {"Q": ("#39b873", "Two presets"), "T": ("#84bdc8", "Typed ending"),
                       "D": ("#efbe60", "Discard draft"), "R": ("#ce99ec", "Recover menu")}
            labels = {}
            for actor, name in enumerate(ACTORS):
                cells = []
                for card in (601, 602):
                    bits = addressed[f"directed_questions_{actor}_{card}"]
                    for slot in range(28):
                        if not bits & (1 << slot):
                            raise ValueError(f"Missing editor check {name}/{card}/{slot}")
                        if slot < 20:
                            preset, pair = divmod(slot, 4)
                            cells.append("T" if preset == 4 or pair == 3 else "Q")
                        else:
                            cells.append("D" if slot < 26 else "R")
                labels[name] = "".join(cells)
            total = sum(map(len, labels.values()))
            top = section(bottom+18, f"Questions for a saved contact    {total} local checks", palette.values())
            # Two rows of 14 squares per contact, with identical wrapping for each companion.
            step = 11
            span = len(labels)*(14*step + 12) + (len(labels)-1)*gap
            bottom = dense_panels(svg, (width-span)//2, top, span, gap, labels, palette, step, "addressed")
            caption = "The first two rows use contact 601 and the last two use 602. Each tests 20 pairs, six exits and two recoveries."
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
        from native_verification import card_reports, guest_responses, partner_replies
        from native_verification import NAME_PROMPTS, profile_name_results, phone_visits
        phone = phone_visits(verification["run"]["tests"], current=False)
        if len(phone) == 5:
            palette = {"A": ("#39b873", "Number stored"), "B": ("#7abfff", "No number")}
            grid = {actor: "ABABB" for actor in phone}
            visits_checked = sum(n for rows in phone.values() for n, _, _ in rows)
            top = section(bottom+18, f"Guest phone numbers    {visits_checked} replies and reloads", palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, grid, palette, 32, "phone")
            caption = ("Each row tests sharing, refusing, revising, canceling on the keypad and withdrawing "
                       "at confirmation, in that order.")
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
        names = profile_name_results(verification["run"]["tests"], current=False)
        if names.keys() == NAME_PROMPTS.keys():
            palette = {"A": ("#39b873", "Nickname"), "B": ("#84bdc8", "Player name"),
                       "C": ("#f2c66b", "Story continues")}
            grid = {}
            for actor, prompts in NAME_PROMPTS.items():
                for rank, *_ in prompts:
                    group = actor + (" · First day" if actor == "Robo" and rank < 100 else " · Regular")
                    editors = names[actor][f"profile_name_{rank}_editors"]
                    grid[group] = grid.get(group, "") + ("AC" if editors == 3 else "AB")
            count = sum(map(len, grid.values()))
            top = section(bottom+18, f"Familiar names in lessons    {count//2} questions    {count} inputs", palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, grid, palette, 24, "name")
            caption = ("In this set, only the earthquake story uses the player’s name "
                       "without asking for another word.")
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
        from native_verification import LESSON_WRITERS, lesson_replies
        replies = lesson_replies(verification["run"]["tests"], current=False)
        if names.keys() == NAME_PROMPTS.keys() and replies.keys() == LESSON_WRITERS.keys():
            palette = {"N": ("#39b873", "Nickname"), "P": ("#84bdc8", "Player"),
                       "C": ("#efbe60", "Continue"), "R": ("#ce99ec", "Ask later")}
            grid = {}
            for actor, writers in LESSON_WRITERS.items():
                pairs = []
                for _, _, at, *_ in sorted(writers, key=lambda row: row[2]):
                    prefix = f"lesson_reply_{at}_"
                    later = replies[actor][prefix+"repeat_600"]
                    first = replies[actor][prefix+"editors_600"] == 1
                    pairs.append("NR" if later else "NC" if first else "NP")
                grid[actor] = "".join(pairs)
            count = sum(map(len, grid.values()))
            label = f"Other familiar names    {count//2} pairs    {count} inputs"
            top = section(bottom+18, label, palette.values())
            # The first two panels fit 24 and 18 columns so each pair stays together.
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, grid, palette, 18, "familiar")
            caption = ("Each pair checks the nickname and the player name. One player answer "
                       "schedules the same topic for a later visit.")
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
        from native_verification import species_entries, species_key, species_results
        stock = species_results(verification["run"]["tests"], current=False)
        if len(stock) == 5 and names.keys() == NAME_PROMPTS.keys() and replies.keys() == LESSON_WRITERS.keys():
            palette = {"N": ("#39b873", "Nickname response"), "U": ("#84bdc8", "Use word"),
                       "E": ("#efbe60", "Edit again")}
            grid = {}
            for actor in ("Toro", "Robo", "Usagi", "Inu"):
                entries = sorted(species_entries(actor), key=lambda e: (e["topic"], species_key(e)))
                marks = []
                for entry in entries:
                    prefix = species_key(entry) + "_"
                    if stock[actor][prefix+"lines"]:
                        marks.append("N")
                    else:
                        marks.append("U" if stock[actor][prefix+"reused"] else "E")
                grid[actor] = "".join(marks)
            label = f"Teaching a species name    {sum(map(len, grid.values()))} inputs"
            top = section(bottom+18, label, palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, grid, palette, 18, "species")
            caption = ("Each tile tests a species in one of the lessons above. All five dictionaries "
                       "contain the word. Four companions have matching questions.")
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
        from native_verification import repeat_word_results
        repeat = repeat_word_results(verification["run"]["tests"], current=False)
        if len(repeat) == 5:
            from native_code_inventory import ACTORS
            from room_outing_cases import REPEAT_WORD_CLASSES, repeat_word_groups

            palette = {"Y": ("#39b873", "Agree"), "N": ("#84bdc8", "Disagree")}
            top = section(bottom+18, "Teaching a familiar word again    1,010 checks", palette.values())
            aliases = {"Occupation or description": "Job or trait", "Something to watch": "Shows"}
            by_size = sorted(enumerate(repeat_word_groups()), key=lambda pair: -len(pair[1]))
            # Ten cells per row, one pair for each companion.
            step = 13
            panel = 10*step + 12
            for index, (arm, variants) in enumerate(by_size):
                column = index % 6
                if index and not column:
                    top = bottom
                field = f"repeat_label_class_{1 << arm}"
                checks = "".join(("Y" if yes else "N") if repeat[actor][field] & (1 << (row*2+yes)) else "-"
                                 for row in range(len(variants)) for actor in ACTORS for yes in (1, 0))
                name = REPEAT_WORD_CLASSES[arm]
                group = {aliases.get(name, name): checks}
                edge = dense_panels(svg, margin+column*(panel+gap), top, panel, gap,
                                    group, palette, step, "repeat-words")
                bottom = max(bottom, edge)
            svg.append(text(margin, bottom+10, "Each row follows one subtype and role. Pairs run from "
                            "Toro to Robo, Usagi, Inu and Kaeru.", 12, "#aec6db"))
            bottom += 19
        visits = guest_responses(verification["run"]["tests"], current=False)
        if len(visits) == 5 and all(v.get("guest_phrase_cases") == 72 for v in visits.values()):
            palette = {"A": ("#39b873", "Draw 24"), "B": ("#84bdc8", "Draw 25"),
                       "C": ("#f2c66b", "Draw 25 with fewer choices")}
            grid = {}
            for actor, v in visits.items():
                # Eight tiles per topic, two topics across. Each preference
                # draw is exercised after four different answer pairs.
                grid[actor] = "".join(
                    "AAAA" + ("CCCC" if v[f"guest_phrase_{i}_25"] < v[f"guest_phrase_{i}_24"] else "BBBB")
                    for i in range(9))
            ranks = sum(v["guest_phrase_visits"] for v in visits.values())
            cases = sum(map(len, grid.values()))
            top = section(bottom+18, f"After a shared secret    {cases} cases    {ranks:,} word choices", palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, grid, palette, 10, "phrase")
            caption = ("Each group of eight covers one guest phrase on visit three. "
                       "The two colors show the same four answer pairs at each draw.")
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
        if len(visits) == 5 and all(v.get("guest_invite_alternatives") == 6 for v in visits.values()):
            palette = {"A": ("#39b873", "Yes"), "B": ("#f2c66b", "No"),
                       "C": ("#7abfff", "After yes"), "D": ("#ce99ec", "After no")}
            # Group the two answers and their next encounters for each subject.
            grid = {actor: "ABCD" * v["guest_invite_accept"] for actor, v in visits.items()}
            paths = sum(map(len, grid.values()))
            top = section(bottom+18, f"Guest invitations    {paths} outcomes", palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, grid, palette, 8, "invite")
            caption = ("Each group of four follows the first two answers and both returns. "
                       "The groups cover an activity, a place and a meal.")
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
        if len(visits) == 5 and all(v.get("guest_memory_replies") == 4 for v in visits.values()):
            palette = {"D": ("#39b873", "Dismiss"), "A": ("#7abfff", "Ask again")}
            grid = {actor: "DA" * v["guest_memory_replies"] for actor, v in visits.items()}
            paths = sum(map(len, grid.values()))
            top = section(bottom+18, f"Remembered answers    {paths} outcomes", palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, grid, palette, 8, "recall")
            caption = ("Each pair follows a previous reply about a partner. The card clears both answers "
                       "and keeps a new request only if asked again.")
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
        card_tests = verification["run"]["tests"]
        from native_verification import card_review_results, card_story_results
        stories = card_story_results(card_tests, current=False)
        if stories:
            palette = {"N": ("#39b873", "First visit"), "R": ("#84bdc8", "Return visit"),
                       "A": ("#efbe60", "Award first"), "Q": ("#ce99ec", "Question first")}
            grid = {actor: "N" * v["new"].bit_count() + "A" + "R" * v["repeat"].bit_count() + "Q"
                    for actor, v in stories.items()}
            paths = sum(map(len, grid.values()))
            heading = f"Stories on visiting cards    {paths} local visits"
            review = card_review_results(card_tests, current=False)
            if review:
                grid["Loopback"] = "SDC"
                palette.update(S=("#70d9bf", "Sent"), D=("#7abfff", "Declined"), C=("#f6ae86", "Cancelled"))
                heading += f"  +  {review['story_reviews']} local reviews"
            top = section(bottom+18, heading, palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, grid, palette, 27 if review else 32, "stories")
            caption = ("Each companion has two rows of answers. The last tile shows a story kept for later "
                       "when an award or question came first.")
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
        from native_verification import calendar_decisions, calendar_inputs, calendar_selections, outing_lessons, outing_returns
        trips = outing_returns(card_tests, current=False)
        if trips:
            from native_code_inventory import ACTORS
            grid = {}
            for (actor, scene), visits in sorted(trips.items()):
                key = ACTORS[actor]
                grid[key] = grid.get(key, "") + ("B" if len(visits) == 2 else "A")
            count = sum(map(len, trips.values()))
            scenes = len({scene for _, scene in trips})
            palette = {"A": ("#39b873", "Manual only"), "B": ("#7abfff", "Manual and timed")}
            label = f"Outings    {len(trips)} pairs    ·    {scenes} scenes    ·    {count} returns"
            top = section(bottom+18, label, palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, grid, palette, 10, "outings")
            note = (f"Scenes in numerical order for each companion. All {len(trips)} visits returned by menu. "
                    f"Another {count-len(trips)} returned on the timer.")
            svg.append(text(margin, bottom+10, note, 12, "#aec6db"))
            bottom += 19
        from native_verification import delivery_views, roof_conversations
        framing = {}
        edges = roof_conversations(card_tests, current=False)
        if edges:
            framing["Rooftop"] = "R" * len(edges)
        for actor, shots in delivery_views(card_tests, current=False).items():
            framing[actor] = "G" * len(shots)
        if framing:
            palette = {"R": ("#84bdc8", "Conversation"), "G": ("#39b873", "Gift delivery")}
            top = section(bottom+18, "Camera movement    " + str(sum(map(len, framing.values()))) + " checks",
                          palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, framing, palette, 24, "framing")
            note = "Roof edges from west to east. Each companion has a separate gift encounter for each of the two answers."
            svg.append(text(margin, bottom+10, note, 12, "#aec6db"))
            bottom += 19
        hall = verification.get("hall_camera")
        if hall and not progress["stale"]:
            legend = (("#39b873", "Update"), ("#7abfff", "Duration"), ("#efbe60", "Checked"))
            count = sum(row['samples'] for row in hall)
            top = section(bottom+18, f"Entrance hall    ASC 162 · {count:,} updates", legend)
            steps = ("Entry", "Hold", "Return", "Door actions", "Commands")
            tile = (width-2*margin-104)//5
            for i, label in enumerate(steps):
                svg.append(text(margin, top+38+i*22, label, 12, "#aec6db"))
            for j, (actor, row) in enumerate(zip(("Toro", "Robo", "Usagi", "Inu", "Kaeru"), hall, strict=True)):
                x = margin+104+tile*j
                svg.append(text(x+(tile-2)/2, top+14, actor, 12, center=True))
                values = (row["entry"], row["held"], row["release"],
                          str(row["doors"].bit_count())+"/4", str(row["commands"].bit_count())+"/6")
                for i, value in enumerate(values):
                    y = top+24+22*i
                    color = legend[(0, 1, 0, 2, 2)[i]][0]
                    tip = f"{actor} · {steps[i]} · {value} · {row['samples']:,} updates in the walk"
                    svg.append(f'<g data-series="hall"><title>{escape(tip)}</title>')
                    svg.append(rectangle(x, y, tile-2, 20, color))
                    svg.append(text(x+(tile-2)/2, y+14, str(value), 12, "#0b1720", center=True))
                    svg.append("</g>")
            svg.append(text(margin, top+149, "Entry and return mark the update on each walk. Hold counts updates at the door.", 12, "#aec6db"))
            bottom = top+158
        excursions = outing_lessons(card_tests, current=False)
        if excursions:
            replaced = all("retries" in menu for group in excursions.values() for menu in group.values())
            palette = {"V": ("#39b873", "First word")}
            if replaced:
                palette["R"] = ("#ce99ec", "Replacement")
            palette["B"] = ("#84bdc8", "Cancel")
            visit = "VR" if replaced else "V"
            grid = {actor: "".join(visit if row[1] else "B" for menu in group.values() for row in menu["rows"])
                    for actor, group in excursions.items()}
            paths = sum(map(len, grid.values()))
            total = sum(map(len, excursions.values()))
            top = section(bottom+18, f"Outing words    {total} menus · {paths:,} paths", palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, grid, palette, 8, "excursion")
            caption = ("Green and purple pair a visit with its replacement word. Blue closes the editor without keeping a draft."
                       if replaced else "Each square shows an invitation choice. Blue ends each menu with Back and Cancel.")
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
        from native_verification import lesson_selectors
        direct = lesson_selectors(card_tests, current=False)
        if direct:
            from native_code_inventory import ACTORS
            from room_outing_cases import SUBTYPE_INDEX, SUBTYPE_RESULTS, subtype_cases

            recorded = verification["run"]["script_coverage"]
            order = {actor: "" for actor in ACTORS}
            answers = order.copy()
            for field, actor, pc, arm, key, cases in subtype_cases():
                name = ACTORS[actor]
                masks = recorded[name]
                reached = all(masks[attr][SUBTYPE_INDEX][arm-1] == "1" for attr in ("switches", "calls"))
                order[name] += "H" if reached else "-"
                for idx, (first, _, result) in enumerate(cases):
                    if direct[field] & (1 << idx):
                        nested = SUBTYPE_RESULTS[key][first] == "food"
                        answers[name] += "B" if result is None else "F" if nested else "A"
            seen = sum(s.count("H") for s in order.values())
            total = sum(map(len, order.values()))
            palette = {"H": ("#39b873", "Branch and call"), "-": ("#7589a2", "No paired trace")}
            top = section(bottom+18, f"Vocabulary menus in script traces    {seen}/{total} observed", palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, order, palette, 16, "selector-trace")
            caption = "The nine squares follow the category switch in each script. Direct tests below never fill this row."
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19

            paths = sum(map(len, answers.values()))
            palette = {"A": ("#39b873", "Category chosen"), "F": ("#84bdc8", "Food or drink submenu"),
                       "B": ("#efbe60", "Back")}
            top = section(bottom+18, f"Vocabulary answers from a test caller    {paths} returns", palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, answers, palette, 11, "selector-answer")
            caption = "Each square checks the chosen category or cancellation before the next question. The test supplies a reserved word."
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
        visits = calendar_decisions(card_tests, current=False)
        if visits:
            palette = {"A": ("#237063", "1–9 paths"), "B": ("#299c63", "10–49"),
                       "C": ("#49cc69", "50–99"), "D": ("#abed77", "100+")}
            grid = {actor: "".join(calendar_shade(row) for row in rows) for actor, rows in visits.items()}
            entries = sum(map(len, grid.values()))
            paths = sum(row["paths"] for rows in visits.values() for row in rows)
            label = f"Calendar    {entries:,} entries · {paths:,} paths"
            top = section(bottom+18, label, palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, grid, palette, 9, "calendar")
            caption = "Each square represents one conversation after three lessons and a friend interview. Brighter squares cover more paths."
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
        initial = calendar_decisions(card_tests, current=False, initial=True)
        if initial:
            palette = {"A": ("#237063", "1–9 paths"), "B": ("#299c63", "10–49"),
                       "C": ("#49cc69", "50–99"), "D": ("#abed77", "100+"),
                       "R": ("#efbe60", "Refused")}
            grid = {actor: "".join("R" if row["declined"] else calendar_shade(row)
                                   for row in rows) for actor, rows in initial.items()}
            paths = sum(row["paths"] for rows in initial.values() for row in rows)
            refused = sum(cells.count("R") for cells in grid.values())
            label = f"Before lessons    {paths:,} paths · {refused} refusals"
            top = section(bottom+18, label, palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, grid, palette, 9, "first-calendar")
            caption = "The same entries in the same order. Counts show entries with a direct return. Amber marks a refusal before the first choice."
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
        combinations = calendar_inputs(card_tests, current=False)
        if combinations:
            palette = {"A": ("#39b873", "Conversation opened"), "R": ("#efbe60", "Script declined")}
            grid = {f"{actor} {index+1}": "".join("A" if count else "R" for count in row["direct"])
                    for actor, entries in combinations.items() for index, row in entries.items()}
            opened = sum(cells.count("A") for cells in grid.values())
            label = f"Household combinations    {opened}/{sum(map(len, grid.values()))} opened"
            top = section(bottom+18, label, palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, grid, palette, 6, "household")
            caption = "Each strip compares two name lessons and an activity, first without a card interview and then with one."
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
        from native_verification import toro_calendar_words
        words = toro_calendar_words(card_tests, current=False)
        if words:
            palette = {"P": ("#efbe60", "Word requested"), "B": ("#84bdc8", "Mixed"),
                       "L": ("#39b873", "All learned")}
            word_grid = {"Winter clothes": "", "Favorite song": ""}
            for name, prefix, last in (("Winter clothes", "layers", "body"), ("Favorite song", "song", "second")):
                for k, row in sorted(words.items()):
                    if k.startswith(prefix + "_") and k.endswith("_" + last):
                        word_grid[name] += "P" if not row else "L" if row >= 163 else "B"
            count = sum(map(len, word_grid.values()))
            top = section(bottom+18, f"Words in calendar conversations    {count} paths", palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, word_grid, palette, 16, "calendar-words")
            caption = "Toro uses the player’s words for clothing, body parts, a song and actions. Each tile covers one answer."
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
        selections = calendar_selections(card_tests, current=False)
        if selections:
            palette = {"S": ("#39b873", "One-time selection"), "P": ("#78d2e7", "Repeatable group")}
            grid = {actor: "".join("S" if len(picks) == 1 else "P" for picks in item["rows"])
                    for actor, item in selections.items()}
            rows = sum(map(len, grid.values()))
            choices = sum(len(picks) for item in selections.values() for picks in item["rows"])
            label = f"Calendar history    {rows} rows · {choices} choices"
            top = section(bottom+18, label, palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, grid, palette, 10, "history")
            caption = "One square per source row. Each selection matched after restoring the history in memory for two birthdays."
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19

        interviews = partner_replies(card_tests, current=False)
        if interviews:
            palette = {"S": ("#84bdc8", "Statement"), "Q": ("#39b873", "One question"),
                       "T": ("#ce99ec", "Two questions")}
            symbols = {1: "S", 2: "QQ", 4: "TTTT"}
            grid = {actor: "".join(symbols[n] for n in widths) for actor, widths in interviews.items()}
            paths = sum(map(len, grid.values()))
            top = section(bottom+18, f"After a card exchange    {paths} paths", palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, grid, palette, 8, "interview")
            caption = ("Each cell is one completed path after a local interview. "
                       "Each topic has one, two or four paths in the order of its answers.")
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
            from native_verification import guest_profile_cases, guest_profile_replies
            variants = guest_profile_replies(card_tests, current=False)
            if variants:
                replay = {actor: "" for actor in interviews}
                for key, name, _, _, _, _, size, _ in guest_profile_cases():
                    replay[name] += symbols[size][0] * variants[key].bit_count()
                paths = sum(map(len, replay.values()))
                top = section(bottom+18, f"Guest profiles and choices    {paths} paths", palette.values())
                bottom = dense_panels(svg, margin, top, width-2*margin, gap, replay, palette, 10, "guest-profile")
                caption = "Additional runs of 20 partner topics vary the guest profile, the selected remark or the compatibility score."
                svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
                bottom += 19
        roles = card_reports(card_tests, current=False)
        if roles:
            fields = card_tests["game-room-talk-state"]["observations"]
            paths = fields["card_replies_changed"]
            # Role order mirrors the interactive view. The eight replies are
            # grouped by the resident who answers the repeated question.
            keys = {"partner": "P", "form_sender": "S", "form_recipient": "R",
                    "deferred_sender": "S", "deferred_recipient": "R"}
            replies = ("B" * (fields["card_birthday_reversals"] // len(roles)) +
                       "L" * (fields["card_relationship_reversals"] // len(roles)))
            card_grid = {actor: "".join(keys[k] for k in row) + replies for actor, row in roles.items()}
            palette = {"P": ("#84bdc8", "Partner topics"), "S": ("#39b873", "Ask"), "R": ("#7abfff", "Reply"),
                       "B": ("#f2c66b", "Birthday changed"), "L": ("#ce99ec", "Relationship changed")}
            count = sum(len(row) for row in roles.values())
            top = section(bottom+18, f"Card exchanges    {count} program traces · {paths} changed answers", palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, card_grid, palette, 11, "card")
            caption = ("Each group starts with the partner pool, then both sides of direct and deferred requests. "
                       "The last eight tiles track new answers.")
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
        from native_verification import gift_capacity, gift_exchanges, gift_replies, opening_presents
        actors = gift_capacity(card_tests, current=False)
        grid = {}
        for actor in actors:
            gifts = card_tests[f"game-{actor.lower()}-outing-gifts"]["observations"]
            if gifts.get("trip_lesson_declined") == 1:
                grid[actor] = "S" + "".join(
                    "R" if gifts[f"trip_lesson_{first}_{answer}_visits"] == 2 else "D"
                    for first in (1, 2) for answer in (1, 2))
        if len(grid) == 5:
            colors = {"S": ("#efbe60", "Declined"), "R": ("#7abfff", "Another lesson"),
                      "D": ("#39b873", "Ready for delivery")}
            trials = sum(map(len, grid.values()))
            top = section(bottom+18, f"Souvenir lessons    {trials} outcomes", colors.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, grid, colors, 32, "souvenir")
            caption = "First decline the lesson. Then try gifts A and B after teaching one word, followed by both choices after teaching two."
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
        seats = gift_exchanges(card_tests, current=False)
        if len(seats) == 5:
            colors = {"A": ("#39b873", "First seat"), "B": ("#7abfff", "Second seat")}
            grid = {actor: "AB" for actor in seats}
            receipts = sum(map(len, seats.values()))
            top = section(bottom+18, f"Gift exchanges    {receipts} receipts", colors.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, grid, colors, 32, "wheel")
            caption = "Each pair checks both seats on the same PC, from the first announcement through the item reaching the bag."
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
        replies = gift_replies(card_tests, current=False)
        if len(replies) == 5:
            colors = {"P": ("#39b873", "Player name"), "C": ("#7abfff", "Card name"),
                      "A": ("#ce99ec", "Local alias"), "R": ("#efbe60", "Changed name")}
            grid = {}
            for actor, pair in replies.items():
                grid[actor] = "".join(
                    "A" if field == 13 else "C" if field == 1 else "R" if row else "P"
                    for seat in pair for row, field, _, mask, _ in seat.values()
                    for bit in (1, 2) if mask & bit)
            trials = sum(map(len, grid.values()))
            top = section(bottom+18, f"Gift replies    {trials} outcomes", colors.values())
            # Two rows of 14 cells per companion, one row per seat.
            bottom = dense_panels(svg, margin, top, width-2*margin, 2*gap, grid, colors, 11, "replies")
            caption = "Each row covers one seat. The seven pairs show both answers for each notebook state and how the companion named the giver."
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
        presents = opening_presents(card_tests, current=False)
        if presents:
            # First five pairs on the first stay, then the same five after a letter.
            colors = {"K": ("#39b873", "First stay · keep"), "D": ("#f2c66b", "First stay · discard"),
                      "L": ("#7abfff", "After a letter · keep"), "T": ("#ce99ec", "After a letter · discard")}
            given = {}
            for actor, visit in presents.items():
                given[actor] = "".join(code for i, code in enumerate("KD"*5 + "LT"*5)
                                       if visit["paths"] & (1 << i))
            outcomes = sum(map(len, given.values()))
            choices = card_tests["game-room-talk-state"]["observations"]["opening_gift_choices"]
            top = section(bottom+18, f"First gifts    {choices} gifts · {outcomes} outcomes", colors.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, given, colors, 8, "present")
            caption = "Each pair shows the same gift kept and discarded. All five draws return to the introduction."
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
        from native_verification import return_letters
        letters = return_letters(card_tests, current=False)
        if len(letters) == 5:
            colors = {"A": ("#39b873", "Load day four · first reply"), "B": ("#f2c66b", "Load day four · second reply"),
                      "C": ("#7abfff", "Midnight · first reply"), "D": ("#ce99ec", "Midnight · second reply")}
            script_grid = {actor: "".join(code for i, code in enumerate("ABCD"*5)
                                          if visit["paths"] & (1 << i)) for actor, visit in letters.items()}
            paths = sum(map(len, script_grid.values()))
            top = section(bottom+18, f"Day-four letters    25 sender and reader pairs · {paths} visits", colors.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, script_grid, colors, 8, "letter")
            caption = "Each reader gets four visits per sender in the order Toro, Robo, Usagi, Inu and Kaeru. All visits include a save and reload."
            if all(visit.get("camera") == visit["paths"] for visit in letters.values()):
                caption = "Four visits per sender in roster order. After reload, R switched views twice. Holding R through the menu kept the camera steady."
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
            if all("trip" in visit for visit in letters.values()):
                scenes = ", ".join(str(visit["trip"]["scene"]) for visit in letters.values())
                outing = f"First outing by reader in roster order · Scenes {scenes}. Both views worked at each destination and back home."
                svg.append(text(margin, bottom+10, outing, 12, "#aec6db"))
                bottom += 19
    if programs and not progress["stale"] and all("ever_direct" in row for row in programs.values()):
        from native_verification import topic_states
        tests = verification["run"]["tests"]
        grid = {}
        for actor, summary in programs.items():
            first, later = (tests[f"game-{actor.lower()}-roster-{key}"]["observations"]
                            for key in ("sweep", "revisit"))
            grid[actor] = topic_results(topic_states(actor, summary["topics"], first, later))
        total_topics = sum(map(len, grid.values()))
        returned = sum(row["ever_direct"] for row in programs.values())
        retried = sum(row["ever_retry"] for row in programs.values())
        palette = {"A": ("#39b873", "Direct return"), "B": ("#67b8f5", "Direct and retried"),
                   "C": ("#efbe60", "Another topic selected"), "G": ("#ce99ec", "Includes recovery")}
        label = f"Topic selection    {returned:,}/{total_topics:,} returned directly    ·    {retried:,} with a retry"
        top = section(bottom+18, label, palette.values())
        palette["H"] = ("#ce99ec", "Recovery without a direct return")
        bottom = dense_panels(svg, margin, top, width-2*margin, gap, grid, palette, 5, "topic")
        note = "One cell per topic across seven vocabulary states. A retry means the game selected a different subject."
        script = verification["run"].get("script_coverage", {})
        if all("roster_paths" in script.get(actor, {}) for actor in programs):
            from native_verification import TOPIC_STATES
            attempts = replacements = recovered = 0
            for actor in programs:
                for i, prefix in enumerate(TOPIC_STATES):
                    group = "revisit" if i == 6 else "sweep"
                    obs = tests[f"game-{actor.lower()}-roster-{group}"]["observations"]
                    attempts += obs[prefix+"paths"]
                    replacements += obs[prefix+"retry"]
                    recovered += obs[prefix+"recovered"]
            note = (f"One cell per topic. In seven vocabulary states, {replacements:,} of {attempts:,} conversations "
                    f"switched subjects. {recovered:,} used recovery.")
        svg.append(text(margin, bottom+10, note, 12, "#aec6db"))
        bottom += 19
    if questions and not progress["stale"]:
        palette = {"A": ("#39b873", "Starting words"), "B": ("#67b8f5", "After lessons"),
                   "C": ("#ce99ec", "Other situations"), "G": ("#eab65a", "Skipped by script"),
                   "-": ("#ff788b", "Unobserved")}
        def count(field):
            return sum(row[field] for row in questions.values())
        label = f'Ordinary questions    {count("sites"):,}/{count("size"):,}    ·    {count("answers"):,}/{count("labels"):,} replies'
        top = section(bottom+18, label, palette.values())
        grid = {actor: row["phases"] for actor, row in questions.items()}
        bottom = dense_panels(svg, margin, top, width-2*margin, gap, grid, palette, 5, "question")
    if programs and not progress["stale"]:
        palette = {"A": ("#39b873", "All commands reached"), "B": ("#4a8fbc", "Partly reached"),
                   "C": ("#d6a652", "Loaded only"), "-": ("#414f60", "Outside this runner")}
        def total(field):
            return sum(row[field] for row in programs.values())
        label = f'Companion procedures    {total("reached"):,}/{total("entries"):,} reached    ·    {total("seen"):,}/{total("total"):,} commands'
        top = section(bottom+18, label, palette.values())
        packed = verification["run"]["script_coverage"]
        grid = {actor: procedure_states(packed[actor]["procedures"] if "conditionals" in row else packed[actor],
                                        row["digits"]) for actor, row in programs.items()}
        bottom = dense_panels(svg, margin, top, width-2*margin, gap, grid, palette, 4, "procedure")
        svg.append(text(margin, bottom+10, "Each square combines commands from verified visits. A single visit may take only one branch.", 12, "#aec6db"))
        bottom += 19
        if all("selection_paths" in packed[actor] for actor in programs):
            palette = {"A": ("#39b873", "First choice only"), "B": ("#67b8f5", "First and later choices"),
                       "C": ("#efbe60", "Later choices only"), "D": ("#ce99ec", "Backup only")}
            paths = {actor: selection_states(packed[actor]["selection_paths"]) for actor in programs}
            all_visits = sum(map(len, paths.values()))
            changed = all_visits - sum(row.count("A") for row in paths.values())
            result = verification["run"]["tests"]["game-topic-conditions"]["observations"]
            contacts = result["returned_contacts"]
            label = (f'After a decline    {changed:,}/{all_visits:,} procedures in retried contacts'
                     f'    ·    {contacts-result["direct"]:,}/{contacts:,} contacts retried')
            top = section(bottom+18, label, palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, paths, palette, 10, "selection")
            note = "Separate controlled conversations. Each cell covers a procedure in the original subject or any later choice."
            svg.append(text(margin, bottom+10, note, 12, "#aec6db"))
            bottom += 19
        from native_verification import contact_endings
        endings = contact_endings(verification["run"]["tests"], current=False)
        if endings:
            palette = {"F": ("#39b873", "First choice"), "R": ("#84bdc8", "Second or third"),
                       "B": ("#efbe60", "Backup"), "-": ("#a0a9b6", "Unobserved"),
                       "P": ("#ce99ec", "Word check")}
            result_rows = {name: "".join(mark if n else "-" for mark, n in zip("FRRB", counts, strict=True))
                      for name, (counts, _) in endings.items()}
            seen_outcomes = sum(len(row)-row.count("-") for row in result_rows.values())
            end_grid = {name: row+"PPP" for name, row in result_rows.items()}
            label = (f"Conversation endings    {seen_outcomes}/{len(end_grid)*4} outcomes"
                     f"    ·    {len(end_grid)*3} isolated word checks")
            top = section(bottom+18, label, palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, end_grid, palette, 23, "endings")
            note = ("First, second, third and backup. The final three squares test the backup with a starting word, "
                    "a new lesson and the player name.")
            svg.append(text(margin, bottom+10, note, 12, "#aec6db"))
            bottom += 19
        from native_verification import topic_exit_groups
        journal = verification["run"]
        exits = topic_exit_groups(journal["tests"], journal.get("script_coverage"), current=False)
        if exits:
            palette = {"A": ("#39b873", "Accept"), "D": ("#84bdc8", "Decline"),
                       "H": ("#ce99ec", "Imported history only"), "W": ("#efbe60", "Used words only"),
                       "-": ("#a0a9b6", "Unseen")}
            sites = "".join(exits.values())
            covered = sites.count("A") + sites.count("D")
            controlled = sites.count("H") + sites.count("W")
            title = (f"Ordinary topic returns    {covered:,}/{len(sites):,} in combined traces"
                     f"    ·    {controlled} separate    ·    {sites.count('-')} unseen")
            top = section(bottom+18, title, palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, exits, palette, 7, "returns")
            note = ("One square per return, in roster order. Separate controls do not increase the combined trace count.")
            svg.append(text(margin, bottom+10, note, 12, "#aec6db"))
            bottom += 19
        if all("conditionals" in row for row in programs.values()):
            palette = {"A": ("#39b873", "Both paths"), "B": ("#efbe60", "One path"),
                       "C": ("#8090a1", "Unseen"), "-": ("#344152", "Outside this runner")}
            tested = 2*total("both") + total("jump_only") + total("fall_only")
            label = (f'Conditional jumps    {total("both"):,}/{total("conditionals"):,} tested both ways'
                     f'    ·    {tested:,}/{2*total("conditionals"):,} outcomes')
            top = section(bottom+18, label, palette.values())
            decisions = {actor: decision_states(grid[actor], packed[actor]["decisions"]) for actor in grid}
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, decisions, palette, 4, "decision")
        from native_verification import topic_condition_groups
        checks = topic_condition_groups(journal["tests"], journal.get("script_coverage"), current=False)
        if checks:
            # Show the same subset and procedure order as the Ordinary topics filter.
            subset = {}
            for actor, data in checks.items():
                index = journal["script_coverage"][actor]
                groups, first = {}, 0
                for field in index["returns"]:
                    group = int(field[:3], 16)
                    decision_count = len(index["decisions"][group])
                    groups[group] = data["marks"][first:first+decision_count]
                    first += decision_count
                subset[actor] = "".join(groups[group] for group in sorted(groups))
            palette = {"3": ("#39b873", "Both paths"), "1": ("#efbe60", "One path"),
                       "H": ("#ce99ec", "Imported flags"), "W": ("#84bdc8", "Previous draws"),
                       "0": ("#8090a1", "Unseen")}
            sites = "".join(subset.values())
            extra = sites.count("H") + sites.count("W")
            remaining = sites.count("1") + sites.count("2") + sites.count("0")
            title = (f"Ordinary topics    {sites.count('3'):,}/{len(sites):,} tested both ways"
                     f"    ·    {extra} separate    ·    {remaining} open")
            top = section(bottom+18, title, palette.values())
            shades = {k: marks.replace("2", "1") for k, marks in subset.items()}
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, shades, palette, 7, "topic-decisions")
            note = "Subset of conditional jumps. The interactive map explains the inputs behind each separate check and open outcome."
            svg.append(text(margin, bottom+10, note, 12, "#aec6db"))
            bottom += 19
        from native_verification import imported_contact_results
        history = imported_contact_results(verification["run"]["tests"], current=False)
        if history:
            palette = {"D": ("#39b873", "Original topic"), "W": ("#84bdc8", "Words reversed"),
                       "R": ("#ce99ec", "Replacement topic")}
            marks = {"Toro": "DDW", "Robo": "DRD", "Inu": "DRD"}
            states = {name: triplet * (history[name.lower()]["cases"] // 3) for name, triplet in marks.items()}
            guards = sum(row["guards"] for row in history.values())
            count = sum(map(len, states.values()))
            top = section(bottom+18, f"Imported contact history    {guards} conditions · {count} inputs",
                          palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, states, palette, 23, "imported")
            caption = ("Each group of three tests a clear flag, table A and table B. "
                       "Constructed save fields add no ordinary visits.")
            svg.append(text(margin, bottom+10, caption, 12, "#aec6db"))
            bottom += 19
        if all("topic_conditions" in row for row in programs.values()):
            palette = {"A": ("#39b873", "All conditions tested both ways"),
                       "B": ("#efbe60", "Missing outcomes"), "-": ("#7589a2", "No local conditions")}
            pairs = {actor: pairing_states(packed[actor], row["digits"]) for actor, row in programs.items()}
            label = (f'Ordinary topics    {total("paired_topics"):,}/{total("branching_topics"):,} paired'
                     f'    ·    {total("topic_both"):,}/{total("topic_conditions"):,} conditions tested both ways')
            top = section(bottom+18, label, palette.values())
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, pairs, palette, 6, "pairing")
            missing = total("branching_topics") - total("paired_topics")
            linear = sum(s.count("-") for s in pairs.values())
            note = (f"{missing:,} topics have gaps. Counts exclude {linear:,} topics without local conditions."
                    " Shared helpers and switches are separate.")
            svg.append(text(margin, bottom+10, note, 12, "#aec6db"))
            bottom += 19
        if all("word_sites" in row for row in programs.values()):
            palette = {"A": ("#39b873", "Known and missing"), "J": ("#7abfff", "Known only"),
                       "F": ("#efbe60", "Missing only"), "C": ("#8090a1", "Unseen")}
            label = (f'Word checks    {total("word_both"):,}/{total("word_sites"):,} tested both ways'
                     f'    ·    Subset of jumps in {total("word_topics"):,} ordinary topics')
            top = section(bottom+18, label, palette.values())
            words = {actor: word_states(packed[actor], row["digits"]) for actor, row in programs.items()}
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, words, palette, 6, "word")
        if all("switches" in row for row in programs.values()):
            palette = {"A": ("#39b873", "Selected"), "B": ("#efbe60", "Other case selected"),
                       "C": ("#8090a1", "Switch unseen"), "-": ("#344152", "Outside this runner")}
            bounded = sum(row.get("bounded_draws", 0) for row in programs.values())
            if bounded:
                palette["D"] = ("#a29acc", "Default excluded by draw")
            label = (f'Switch cases    {total("selected_arms"):,}/{total("arms"):,} selected'
                     f'    ·    {total("used_switches"):,}/{total("switches"):,} switches reached')
            top = section(bottom+18, label, palette.values())
            choices = {actor: switch_states(grid[actor], packed[actor]["switches"],
                                           packed[actor].get("draw_defaults")) for actor in grid}
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, choices, palette, 4, "switch")
            note = (f"{bounded:,} defaults follow a draw with a case for every possible result. "
                    "They stay in the total and earn no credit." if bounded else
                    "Each switch includes a final default case. Some choices may be unreachable.")
            svg.append(text(margin, bottom+10, note, 12, "#aec6db"))
            bottom += 19
        if all("call_sites" in row for row in programs.values()):
            palette = {"A": ("#39b873", "Entered target"), "B": ("#7abfff", "Other handling"),
                       "M": ("#efbe60", "Both observed"), "C": ("#8090a1", "Unseen"),
                       "-": ("#344152", "Caller outside runner")}
            visited = total("call_targets") + total("call_other") + total("call_mixed")
            label = (f'Script calls    {visited:,}/{total("call_sites"):,} sites reached'
                     f'    ·    {total("indirect_calls"):,} indirect sites')
            top = section(bottom+18, label, palette.values())
            calls = {actor: call_states(grid[actor], packed[actor]["calls"]) for actor in grid}
            bottom = dense_panels(svg, margin, top, width-2*margin, gap, calls, palette, 4, "call")
            svg.append(text(margin, bottom+10, "Other handling includes C++ routines, pauses and redirects. A call does not prove a return.", 12, "#aec6db"))
            bottom += 19
    height = bottom + margin - gap
    return (f"<svg xmlns='http://www.w3.org/2000/svg' width='{width}' height='{height}' "
            f"viewBox='0 0 {width} {height}' role='img' aria-label='Native port map'>\n"
            "<title>Native port map with implementations, Windows build verification and code inventory</title>\n"
            + rectangle(0, 0, width, height, "#0d141c")
            + "\n<g font-family='Segoe UI, Arial, sans-serif'>\n"
            + "\n".join(svg) + "\n</g>\n</svg>\n")
