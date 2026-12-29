"""Pack room and destination ASC requests, control data and their DVS/DAKs."""
import struct
from pathlib import Path

from extract_bpar import BparArchive
from iso_reader import Region, require
from model_formats import parse_asc
from ksc_format import parse_code, parse_header
from package_post_profile import mesh_blob
from package_room_activity_selector import project_activity_rows
from package_room_activity_topic import project_topic_bodies, scheduled_room_row
from package_room_common_topic import (GIFT_SOURCES, OUTING_ACTORS, WAKE_CHECKS, collect_named_contacts,
                                       gift_procedures, introduction_wait, outing_prompts, room_invitation, room_sleep_check)
from package_room_talk import (EXCHANGE_ROUTES, NAMED_INTROS, NAMED_PENULTIMATE, actor_event_row, named_actor_entries,
                               named_room_blocks, robo_event_row, robo_room_blocks)


# Within the scene body, GAME37 has selected KURO for these motion-helper calls.
# The intervening 39 uses builtin 22 directly.
KURO_REQUESTS = (0x13, 0xa8, 0xdb)
# GAME37 selects record 1 at these delivery operands, including the two
# direct calls at +12B and +136. Keep the receiver tied to the call site.
GIFT_GUEST_REQUESTS = (0x12b, 0x136, 0x1b7, 0x1be, 0x1c5, 0x1e2, 0x1e9, 0x1f0)


def posture_requests(script, species, motion):
    """Check the GAME23 switch before selecting the room posture ASCs."""
    # The switch begins after the GAME45 lock and the first posture read.
    base = WAKE_CHECKS[species][0] + 0xac
    def branch(pc, opcode, target):
        return script[base+pc] == opcode and int.from_bytes(
            script[base+pc+1:base+pc+4], "little") == base + target

    require(script[base+0x1c:base+0x22] == bytes.fromhex("80 17 84 8b f0 02")
            and script[base+0x27] == 0x13, f"{species} lost GAME23 before posture selection")
    cursor = 0x28
    for value, entry in ((0, 0x2f), (1, 0x5b), (3, 0x92), (4, 0xdf), (5, 0x116), (7, 0x14d)):
        tag, = struct.unpack_from("<I", script, base+cursor)
        require(tag == 0x20000000 | value and cursor+7 == entry
                and branch(entry, 0x21, -0x1c), f"{species} unexpected posture arm {value}")
        cursor = int.from_bytes(script[base+cursor+4:base+cursor+7], "little") - base
    require(cursor == 0x189 and script[base+cursor:base+cursor+4] == bytes(4),
            f"{species} unexpected posture switch end")

    # When a different pose is requested, state 0 goes straight to the
    # compare and one-tick wait. Only state 1 issues the sitting command.
    for arm, tail in ((0x2f, 0x50), (0x5b, 0x7c)):
        require(branch(arm+5, 0x11, arm+13) and branch(arm+9, 0x10, 0x18d)
                and branch(arm+0x11, 0x11, arm+0x16) and script[base+arm+0x15] == 0x31
                and script[base+arm+0x16:base+arm+0x1c] == bytes.fromhex("90 00 00 80 01 c0")
                and branch(arm+0x1c, 0x11, tail) and script[base+tail-1] == 0x31,
                f"{species} unexpected moving or standing test")
    require(branch(0x50, 0x10, 0x18d) and branch(0x194, 0x11, 0x19c)
            and script[base+0x19c:base+0x19f] == bytes.fromhex("80 01 44")
            and script[base+0x1a2:base+0x1a8] == bytes.fromhex("80 17 84 8b f0 02")
            and branch(0x1aa, 0x10, 0x24), f"{species} unexpected travel posture retry")
    found = set()
    for delta, expected in ((0x7c, 144), (0xbd, 147), (0xc9, 145), (0x100, 151),
                            (0x137, 152), (0x16e, 150), (0x17a, 146)):
        pc = base+delta
        op, command = struct.unpack_from("<BH", script, pc)
        require(op == 0x81 and command == expected and script[pc+3:pc+8] == motion,
                f"{species} unexpected posture ASC at {pc:x}")
        found.add(command)
    return found


def cold_room_actor_media(root, boot, *, effect_test=False):
    def member(archive, name):
        part = archive.payload(archive.by_name(name))
        return part.read(0, part.size)

    # BD28, 8D78, 8EC4 and 08A88 use separate main-module data tables.
    ph = struct.unpack("<I", boot.read(28, 4))[0]
    code, data = [struct.unpack("<I", boot.read(ph + i * 32 + 4, 4))[0] for i in range(2)]
    def game_name(table, slot):
        ptr, = struct.unpack("<I", boot.read(data + table + slot * 4, 4))
        return boot.read(code + ptr, 12).split(b"\0")[0].decode("ascii")

    shared = BparArchive(root.payload(root.by_name("DATA.BPM")))
    coordinates = member(shared, "SEQ/SEQUENCE_COORD.BIN")
    files = {}
    routes = list(zip((0x8938B, 0x672A2, 0x631CB, 0x673DB, 0x671D4),
                 (0x8DE46, 0x6BD07, 0x67BEA, 0x6BDBF, 0x6BBD2),
                 (0x8D798, 0x6B659, 0x6753C, 0x6B711, 0x6B524),
                 (0x8D91B, 0x6B7DC, 0x676BF, 0x6B894, 0x6B6A7),
                 (0x8940D, 0x67324, 0x6324D, 0x6745D, 0x67256),
                 (0x1A62, 0x1A63, 0x1A78, 0x1A78, 0x1A78)))
    guest_commands = set()
    for actor in range(6):
        species = game_name(0xd7c, actor)
        body = game_name(0xd58, actor)
        group = BparArchive(root.payload(root.by_name(species + ".BPM")))
        def at(pc, expected):
            return script.startswith(bytes.fromhex(expected), pc)
        invite_motion = 0
        if actor < 5:
            entrance, walk, turn, zoom, invite, repeat = routes[actor]
            scripts = BparArchive(root.payload(root.by_name("KS" + species + ".BPM")))
            script_file = member(scripts, species + ".KSC")
            script = script_file[28:]
            require(at(entrance, "30 01 91 00 00 81 b0 00 51") and
                at(walk, "81 9d 00 20 01") and at(turn, "81 b2 00 20 01") and
                script[walk+5:walk+11] == script[turn+5:turn+11] and
                at(zoom, "80 01 20 01") and at(zoom+7, "80 0f 44") and
                at(invite, "30 03 80 2b 80 01 8b f0 02") and
                at(repeat, "90 01 00 84 8b 22 02 8b 23 00 80 3c 44"),
                "Unknown cold-room KSC entrance or greeting")
        # Each cold first conversation uses entry 1 of its species' event
        # table. Element 0 of that row is the requested invitation ASC, and
        # element 1 is the species-specific callback invoked by the script.
            lookup = (0x89896, 0x677AD, 0x636D6, 0x678E6, 0x676DF)[actor]
            require(at(lookup, "51 91 01 00 95"), "Unknown invitation table resolver")
            table, = struct.unpack_from("<H", script, lookup + 5)
            header = parse_header(script_file)
            def global_word(index):
                require(index < header.global_count, "Room greeting global index")
                return struct.unpack_from("<I", script_file, header.global_start + 4*index)[0]
            row_ref = global_word(table+2)
            require(global_word(table) == 0x90000008 and row_ref >> 16 == 0xb004,
                    "Unknown invitation row address")
            row = row_ref & 0xffff
            require(global_word(row) == 0x90000002 and global_word(row+1) >> 28 == 2
                    and global_word(row+2) >> 28 == 7, "Invalid invitation pair")
            invite_motion = global_word(row+1) & 0x0fffffff
        asc = parse_asc(member(group, species + "/" + species + ".ASC"))
        requests = {1, 5, 9, 153, 154, 157, 176, 178, invite_motion}
        if actor < 5:
            # The idle routine can play both the long and the short action
            # before returning to the regular activity selector.
            long_pc = (0x137fe, 0x14266, 0x13e05, 0x14890, 0x14381)[actor]
            short_pc = long_pc + 0x22
            require(at(long_pc, "81 a2 00") and at(long_pc+8, "0c 8b 23 00")
                    and script[long_pc+3:long_pc+8] == script[walk+3:walk+8]
                    and at(short_pc, "95") and at(short_pc+3, "80 02 8b 11 01 89 f4")
                    and script[short_pc+10:short_pc+15] == script[walk+3:walk+8]
                    and at(short_pc+15, "8b 23 00"), "Unexpected timed action dispatch")
            pair, = struct.unpack_from("<H", script, short_pc+1)
            commands = [global_word(pair+i) for i in range(3)]
            require(commands == [0x90000002, 0x200000a8, 0x200000ab], "Unknown timed action alternatives")
            requests.update((script[long_pc+1], commands[1] & 0x0fffffff, commands[2] & 0x0fffffff))
            # 13857 consumes the Shiritori promotion flag before the usual
            # activity selector. This ASC is absent from the random table.
            promotion = long_pc + 0x6c
            require(at(promotion-7, "94") and at(promotion-4, "11") and at(promotion, "81 20 01")
                    and script[promotion+3:promotion+8] == script[walk+3:walk+8]
                    and at(promotion+8, "95") and at(promotion+11, "86 51 8b 23 00")
                    and script[promotion-6:promotion-4] == script[promotion+9:promotion+11],
                    "Unknown Shiritori promotion command")
            requests.add(struct.unpack_from("<H", script, promotion+1)[0])
            # 137A7 and 137B9 draw separately, waiting for the first ASC
            # before consuming the second draw. Use each companion's own globals.
            for site, count, first in ((long_pc-0x57, 5, 157), (long_pc-0x45, 8, 178)):
                require(at(site, "95") and at(site+3, f"80 {count:02x} 8b 11 01 89 f4")
                        and script[site+10:site+15] == script[walk+3:walk+8]
                        and at(site+15, "8b 23 00"), "Unexpected sleep action dispatch")
                table_index, = struct.unpack_from("<H", script, site+1)
                require(global_word(table_index) == 0x90000000 | count, "Bad sleep action count")
                for i in range(count):
                    command = global_word(table_index+1+i)
                    require(command == 0x20000000 | (first+i), "Unexpected sleep action")
                    requests.add(command & 0x0fffffff)
            # 8D5D0 and the equivalent posture helper precede both actions.
            requests.update(posture_requests(script, species, script[walk+3:walk+8]))
            off = WAKE_CHECKS[species][0]+0x39b
            require(at(off, "81 9c 00") and script[off+3:off+8] == script[walk+3:walk+8]
                    and at(off+8,"8b 23 00"), "Unexpected TV control")
            requests.add(script[off+1])
            instructions = parse_code(script_file)
            _, gift_scene, gift_calls = gift_procedures(species, script_file, instructions)
            callbacks, _, _ = room_invitation(script_file,header,species,instructions)
            callbacks.update(room_sleep_check(script_file,header,species,instructions)[0])
            inside = False
            for op in instructions:
                pc = op["code_offset"]
                if op["opcode"]==0x30:
                    inside = pc in callbacks
                if inside and op["opcode"]==0x80 and at(pc+2,"84 8b 22 02"):
                    requests.add(script[pc+1])
        activity_ids = set()
        if actor == 1:
            blocks = robo_room_blocks(script_file,instructions)
            contacts, _, _=collect_named_contacts(script_file,species,instructions)
            blocks.update(named_room_blocks(script_file,instructions,contacts))
            for event in (2,3):
                requests.add(robo_event_row(script_file, header, event)[0])
            for pc in (0x6b510, 0x6b551, 0x6b55d, 0x6b594, 0x6b5cb,
                       0x6b602, 0x6b60e, 0x6b65c, 0x6b675, 0x67372,
                       0x67532, 0x67544, 0x675cc, 0x675de, 0x6b777, 0x6b783):
                require(script[pc-3] == 0x81 and at(pc, "20 01 d7 3e 01"),
                        "Unknown ROBO contact ASC call")
                requests.add(struct.unpack_from("<H", script, pc-2)[0])
            require(at(0x67417, "20 01 d7 3e 01"), "Unknown ROBO scheduled motion dispatch")
            for setter in (0x673a6, 0x673bc, 0x673e0):
                require(script[setter] == 0x81 and at(setter+3,"51"), "Invalid ROBO scheduled reply ASC")
                requests.add(struct.unpack_from("<H",script,setter+1)[0])
            for op in instructions:
                pc = op["code_offset"]
                if op["opcode"] == 0x80 and at(pc+2,"84 8b 22 02") and any(
                        start <= pc < start+len(data) for start,data in blocks.items()):
                    requests.add(script[pc+1])
        if species in NAMED_INTROS:
            contacts, _, _=collect_named_contacts(script_file,species,instructions)
            blocks = named_room_blocks(script_file, instructions,
                                       set(named_actor_entries(species, instructions, script_file)) | contacts)
            _, motion, scene, _ = NAMED_PENULTIMATE[species]
            motion_call = f"2001{motion.to_bytes(3, 'little').hex()}"
            for op in instructions:
                pc = op["code_offset"]
                if op["opcode"] == 0x80 and at(pc+2,"84 8b 22 02") and any(
                        start <= pc < start+len(raw) for start, raw in blocks.items()):
                    requests.add(script[pc+1])
                if (op["opcode"] == 0x81 and at(pc+3,motion_call)
                        and pc-scene not in KURO_REQUESTS and pc-gift_scene not in GIFT_GUEST_REQUESTS) and any(
                        start <= pc < start+len(raw) for start, raw in blocks.items()):
                    requests.add(struct.unpack_from("<H", script, pc+1)[0])
            requests.update((30,74,144,146,147,150,151,152,186))
            for event in range(2,7):
                requests.add(actor_event_row(script_file, header, NAMED_INTROS[species][0], event)[0])
            # Local 1 carries the selected reply to the restored primary actor.
            for offset in (0x5b, 0x71, 0x95):
                pc=scene+offset
                require(script[pc]==0x81 and at(pc+3,"51"),"Unknown named actor reply motion")
                requests.add(struct.unpack_from("<H",script,pc+1)[0])

        # Activity eligibility is evaluated by the live selector. Keep all
        # its targets, including the sleeping and dreaming postures at home.
        if actor < 5:
            rows = project_activity_rows(script_file, species)
            activity_ids.update(row[1] for row in struct.iter_unpack("<7H", rows[8:]))
            requests.update(activity_ids)
            # During local introductions the script chooses F6(local[0]).
            # These commands are data, so a scan for immediate GAME calls
            # misses the actor's 17 possible moves while waiting for a player.
            dispatch = 0x8ddb5 if not actor else EXCHANGE_ROUTES[species][0]
            cursor = dispatch + 0x290
            idle = int.from_bytes(script[cursor+1:cursor+4], "little")
            require(script[cursor] == 0x21 and at(idle+2, "4e 00 00 11 00") and
                    at(idle+0x29, "80 11 71 00 00"), "Unexpected introduction action list")
            for pc in range(idle+7, idle+0x29, 2):
                require(script[pc] == 0x80, "Unknown introduction motion")
                requests.add(script[pc+1])
            # A visit can be discussed during a later ordinary conversation.
            # Keep the short motion requests in both confirmation responses
            # even when this actor's ordinary topic catalogue omits them.
            selected = introduction_wait(script_file, header, dispatch)
            in_selection = False
            for op in instructions:
                pc = op["code_offset"]
                if op["opcode"] == 0x30:
                    in_selection = pc in selected
                if in_selection and op["opcode"] == 0x80 and at(pc+2, "84 8b 22 02"):
                    requests.add(script[pc+1])
        if 1 <= actor <= 4:
            _, prompts = outing_prompts(script_file, species, instructions)
            requests.update(prompts)
            depart = OUTING_ACTORS[actor][4]
            require(script[depart+0x1df] == 0x21, "Unknown actor outing preparation")
            preparation = int.from_bytes(script[depart+0x1e0:depart+0x1e3], "little")
            require(at(preparation+0x33, "81 ae 00 20 01") and
                    at(preparation+0x3e, "81 af 00 20 01"), "Unknown actor outing motion")
            requests.update((174,175))
            # The return trip uses the actor's 16-bit motion helper. ROBO's
            # ordinary builtin-22 scan only sees short immediate commands.
            transfer = GIFT_SOURCES[species].transfer
            handler = script[preparation+0x38:preparation+0x3b]
            for offset in (0x9c, 0xa7, 0xb2, 0xbd, 0xd6, 0xe1, 0xfb, 0x106, 0x115):
                pc = transfer + offset
                require(script[pc] == 0x81 and script[pc+3:pc+8] == b"\x20\x01" + handler,
                        "Unexpected post-transfer motion for " + species)
                requests.add(struct.unpack_from("<H", script, pc+1)[0])
            # Mood variants and the seated second controller share the room locomotion owner.
            requests.update((2, 3, 4, 6, 7, 8, 10, 11, 12, 13))

        if actor < 5:
            # The active script selects one primary and two visiting commands
            # by destination. The guest bank is the union of all five scripts.
            scene, calls = gift_scene, gift_calls
            inventory = GIFT_SOURCES[species].inventory
            motion = b"\x20\x01" + calls[9].to_bytes(3, "little")
            require(motion == script[walk+3:walk+8], "Gift motion belongs to another actor")
            # In a peer exchange the same helper moves this resident in
            # front of PRESENT. This call follows GAME61(2) and event 32.
            meeting = int.from_bytes(script[dispatch+0x218:dispatch+0x21b], "little")
            swap = int.from_bytes(script[meeting+0x10f:meeting+0x112], "little")
            require(at(dispatch+0x216, "20 01") and at(meeting+0x10e, "21")
                    and swap == meeting-0x85d and at(swap+0x3f, "80 3d 80 02 8b f0 02 21")
                    and at(swap+0x4a, "81 10 01") and script.startswith(motion, swap+0x4d),
                    "Unexpected gift speaker action")
            requests.add(struct.unpack_from("<H", script, swap+0x4b)[0])
            require(at(meeting+0x9c, "81 0a 01") and script.startswith(motion, meeting+0x9f)
                    and at(meeting+0xa4, "8b 23 00"), "Unexpected meeting speaker placement")
            requests.add(struct.unpack_from("<H", script, meeting+0x9d)[0])
            # Each actor script has two rows of two action IDs. The row is
            # selected by the phase of the exchange, the column by the seat.
            transfer = int.from_bytes(script[meeting+0xf1:meeting+0xf4], "little")
            require(at(meeting+0xf0, "21") and transfer == meeting-0xa7c,
                    "Unexpected card handoff")
            actions, = struct.unpack_from("<H", script, transfer+0x55)
            require(global_word(actions) == 0x90000002, "Missing card action rows")
            for step in range(2):
                row = actions+3+3*step
                require(global_word(actions+1+step) == (0xb0040000 | row)
                        and global_word(row) == 0x90000002, "Unexpected card action row")
                for seat in range(2):
                    command = global_word(row+1+seat)
                    require(command == 0x20000000 + 267+2*step+seat, "Unexpected card seat action")
                    requests.add(command & 0xffff)
            for delta in (0x65, 0x105, 0x110):
                requests.add(struct.unpack_from("<H", script, transfer+delta+1)[0])
            for commands, offset in ((requests, 0xa0), (guest_commands, 0xc3), (guest_commands, 0xd2)):
                pc = scene+offset
                require(script[pc] == 0x95 and at(pc+3, "90 00 00 f4") and script.startswith(motion, pc+7),
                        "Unexpected gift motion lookup")
                index, = struct.unpack_from("<H", script, pc+1)
                require(global_word(index) == 0x90000014, "Invalid gift motion count")
                for i in range(1, 20):
                    command = global_word(index+1+i)
                    require(command >> 16 == 0x2000, "Invalid gift motion")
                    commands.add(command & 0xffff)
            for commands, base, offsets in (
                (requests, inventory, (0xd, 0x67, 0x72, 0x7d, 0x88, 0xaf, 0xbe, 0xd3, 0xda, 0xe5, 0xec)),
                (guest_commands, scene, GIFT_GUEST_REQUESTS),
            ):
                for offset in offsets:
                    pc = base+offset
                    require(script[pc] == 0x81 and (script.startswith(motion, pc+3) or at(pc+3, "51")),
                            "Unexpected outing gift command")
                    commands.add(struct.unpack_from("<H", script, pc+1)[0])
            require(struct.unpack("<I", boot.read(code + 0xd8f48 + 37*4, 4))[0] == 0x1c750 and
                    struct.unpack("<2I", boot.read(code + 0xd9124, 8)) == (0, 1),
                    "Unknown GAME37 record selection")
            for offset in (0xbc, 0xfc, 0x113, 0x156, 0x196, 0x239):
                pc = scene+offset
                require(at(pc, "80 25 80 01 8b f0 02") or at(pc, "80 25 85 8b f0 02"),
                        "Unexpected change of actor in the delivery")
            # GAME37 toggles the actor even on two consecutive calls with
            # the same argument. Reaction lengths differ with the speaker.
            roles = {calls[n]: guest_commands if n in (11, 13, 14, 19) else requests
                     for n in (11, 12, 13, 14, 15, 19, 20)}
            commands = None
            for op in instructions:
                pc = op["code_offset"]
                if op["opcode"] == 0x30:
                    commands = roles.get(pc)
                if commands is not None and op["opcode"] == 0x80 and at(pc+2, "84 8b 22 02"):
                    commands.add(script[pc+1])

        if actor == 5:
            # 1A108 constructs KURO. GAME37 changes which model owns each request.
            require(species == body == "KURO", "Unknown secondary room model")
            requests = set(range(1, 13))
            for pc in (0x89447, 0x894dc, 0x8950f):
                require(toro_script[pc] == 0x81, "Unknown secondary room command operand")
                requests.add(struct.unpack_from("<H", toro_script, pc+1)[0])
            require(toro_script[0x8946e:0x89474] == bytes.fromhex("80 27 84 8b 22 02"),
                    "Unknown secondary room reaction")
            requests.add(toro_script[0x8946f])
            requests.update(guest_commands)
            # 6734B selects the same secondary actor before these four ROBO requests.
            robo_archive = BparArchive(root.payload(root.by_name("KSROBO.BPM")))
            robo_member = robo_archive.payload(robo_archive.by_name("ROBO.KSC"))
            robo = robo_member.read(28,robo_member.size-28)
            for pc in (0x6735e,0x673f3,0x67426):
                require(robo[pc]==0x81 and robo[pc+3:pc+8]==bytes.fromhex("2001d73e01"),
                        "Unknown ROBO secondary actor motion")
                requests.add(struct.unpack_from("<H",robo,pc+1)[0])
            for name, (_, motion, scene, _) in NAMED_PENULTIMATE.items():
                archive = BparArchive(root.payload(root.by_name("KS" + name + ".BPM")))
                segment = archive.payload(archive.by_name(name + ".KSC"))
                companion_script = segment.read(28,segment.size-28)
                signature = b"\x20\x01" + motion.to_bytes(3, "little")
                for offset in KURO_REQUESTS:
                    pc = scene+offset
                    require(companion_script[pc]==0x81 and companion_script.startswith(signature,pc+3),
                            "Unknown secondary motion for " + name)
                    requests.add(struct.unpack_from("<H",companion_script,pc+1)[0])
        if actor == 0:  # Reached NEKO first conversation and gift reply.
            toro_script = script
            for pc in (0x89458, 0x8948f, 0x894a5, 0x894c9, 0x89618, 0x8962a):
                require(script[pc] == 0x81, "Unknown primary room command operand")
                requests.add(struct.unpack_from("<H", script, pc+1)[0])
            requests.update((20, 29, 35, 36, 38, 39, 42, 43, 48, 60, 74, 87, 156, 186))
            # With caller argument 1, posture 3 uses this action and waits.
            require(at(0x8d68d, "81 93 00 20 01 6f 34 01"), "Unknown posture-three action")
            requests.add(struct.unpack_from("<H", script, 0x8d68e)[0])
            # 1308E calls 1346F with the door sequence, the following walk,
            # and the looping departure pose. Read each original ASC ID.
            # 1264E applies four scene-state ASCs after adopting the target.
            for pc in (0x130c1, 0x130cc, 0x130ea, 0x126ea, 0x126f5, 0x12700, 0x1270b):
                require(script[pc] == 0x81 and at(pc+3, "20 01 6f 34 01"),
                        "Unknown outing departure actor request")
                requests.add(struct.unpack_from("<H", script, pc+1)[0])
            # These decoded instructions push the requested ASC and nil
            # for builtin 22. Keep the bytecode site, so inline text and
            # other immediate operands cannot introduce a motion.
            for pc in (
                0x29b9, 0x2a75, 0x2a86,  # shared introductions
                0x3f53, 0x3f70, 0x3f8f, 0x41cf, 0x94d3,  # answer reactions
                0x846b1, 0x846ec, 0x84722, 0x84770, 0x847fc, 0x8480f,
                0x84841, 0x84861, 0x8489c, 0x848ff, 0x84951, 0x84986,
                0x849c6, 0x84a76, 0x84a92, 0x84ad9, 0x84b11,
                0x84f75, 0x84f94, 0x84fdd, 0x8501e, 0x8503d,
                0x8508a, 0x850a4, 0x850e3, 0x85118, 0x85149, 0x85160,
                0x85190, 0x851e3, 0x85220, 0x85250,
                0x852a6, 0x85302, 0x8533d, 0x8537c, 0x853a9, 0x853c7, 0x853f8,
            ):
                require(script[pc] == 0x80 and at(pc+2, "84 8b 22 02"),
                        "Unknown room conversation ASC call")
                requests.add(script[pc+1])
            # Include reactions in shared helpers as well as the selected topics.
            # For example 94E8's affirmative branch requests ASC 99 at 94FF.
            topic_blocks, _ = project_topic_bodies(script_file, instructions)
            for event in (2, 3, 6, 4, 5):
                scheduled_motion, _ = scheduled_room_row(script_file, header, event)
                requests.add(scheduled_motion & 0x0fffffff)
            topic_start = None
            for op in instructions:
                pc = op["code_offset"]
                if pc in topic_blocks:
                    topic_start = pc
                if topic_start is not None and pc >= topic_start + len(topic_blocks[topic_start]):
                    topic_start = None
                if topic_start is not None and op["opcode"] == 0x80 and at(pc+2, "84 8b 22 02"):
                    requests.add(script[pc+1])
            # B834/B848/B85C rebind the standard stand/walk/run DAKs by
            # A690(+54), including quiet-hours mood changes during the return.
            requests.update((2, 3, 4, 6, 7, 8, 10, 11, 12))
            requests.add(13)  # B9B8: second channel of actor mode 3 uses BA60(13).
        # Check the speaker on the script's requests before adding any
        # direct test commands or the rest of the animation bank.
        guest_actions = set(range(253, 261))
        require(requests & guest_actions == (guest_actions if actor == 5 else set()),
                "Gift motion assigned to the wrong actor")
        require(actor != 0 or 28 in requests, "Missing Toro reaction at C5AE")
        require((272 in requests) == (actor < 5), "Wrong gift exchange speaker")
        for command in range(266, 272):
            require((command in requests) == (actor < 5), "Wrong card speaker or seat")
        if effect_test:
            # BA60 also scans across the empty ASQs before Kuro 15 and 20.
            # The isolated fixture runs the production two-channel selector.
            requests.update(range(1, 21 if actor == 5 else 18))
            # The source ASC table exposes single-animation entries for effect
            # motions. Keep these for direct actor requests as well as sequences.
            effect_commands = ((1062,1063,1193,1263), (1062,1063,1193,1202,1205,1263),
                               (1062,1063,1263), (1062,1063,1263),
                               (1062,1063,1203,1205,1263), (1264,1266,1267))
            requests.update(effect_commands[actor])
        commands = {}
        motions = set()
        points = {9, 15, 16}
        widths = {0x8000: 1, 0x8001: 2, 0x8010: 3, 0x8020: 2, 0x8021: 1,
                  0x8030: 3, 0x8031: 1, 0x8040: 2, 0x8041: 1, 0x8042: 1, 0x8043: 1}
        remaining = set(requests)
        if not effect_test:
            # B1D4 passes the positive ASC record number to the actor.
            # Keep all ASQ payloads in order, including selector records.
            remaining.update(range(1, len(asc["blocks"])+1))
        while remaining:
            command = remaining.pop()
            require(0 < command <= len(asc["blocks"]), f"Invalid ASC target {species} {command}")
            words = commands[command] = asc["blocks"][command-1]["words"]
            index = 0
            while index < len(words):
                op = words[index]
                require(op in widths and index + widths[op] <= len(words),
                        f"Unsupported {species} ASC {command} opcode {op:#x}")
                if op == 0x8000:
                    break
                if op == 0x8001 and words[index+1] not in commands:
                    remaining.add(words[index+1])
                if op == 0x8030 and words[index+1] in (3, 4, 11):
                    points.add(words[index+2])
                if op == 0x8010:
                    motions.add(words[index+1])
                index += widths[op]
        require(all(8*point+8 <= len(coordinates) for point in points),
                f"Invalid {species} ASC movement point")
        ordered = sorted(motions)
        dak = [species + "/" + asc["names"][i]["name"].upper() + ".DAK" for i in ordered]
        model = mesh_blob(group, species + "/" + body + ".DVS", dak, species + "/GIM")
        control = bytearray(b"CSA5" if actor < 5 else b"CSA4")
        def words(values):
            control.extend(struct.pack("<" + "I" * len(values), *values))
        anchor, = struct.unpack("<I", boot.read(code + 0xd7df8 + 4 * actor, 4))
        words([invite_motion, anchor, len(ordered), *ordered, len(commands)])
        for index, ops in sorted(commands.items()):
            words([index,len(ops),*ops])
        words([len(activity_ids), *sorted(activity_ids)])
        words([len(points)])
        for index in sorted(points):
            words([index])
            control.extend(coordinates[8*index:8*index+8])
        # BE90/A928 assign the second controller to this species' signed
        # node list. The first controller supplies the complementary group.
        ptr, = struct.unpack("<I", boot.read(data + 0x3d6c + 4*actor, 4))
        nodes = []
        for n in range(128):
            node, = struct.unpack("<h", boot.read(data + ptr + 2*n, 2))
            if node < 0:
                break
            nodes.append(node)
        require(nodes and len(nodes) < 128, "Invalid actor channel node list")
        words([len(nodes), *nodes])
        if actor == 5:
            # 1A16C/1A174 supply x and degrees to BD78. Two other axes are zero.
            x, degrees = struct.unpack("<2f", boot.read(code+0xd8eec,8))
            pi, half_turn = struct.unpack("<2f", boot.read(code+0xd7ee4,8))
            control.extend(struct.pack("<4f", x, 0., 0., degrees*pi/half_turn))
        else:
            control.extend(boot.read(data+0x4180,12))
            control.extend(boot.read(code+0xd7ee0,4))
        if actor < 5:
            control.extend(boot.read(data+0x4180+16*12,12))  # D2D0, roof selector 12
        for stride in range(0,32,4):
            ptr, = struct.unpack("<I",boot.read(data+0x4060+32*actor+stride,4))
            segments=[]
            while len(segments)<8:
                d,t=struct.unpack("<ii",boot.read(data+ptr+8*len(segments),8))
                if t==-1: break
                require(d>=0 and t>0,"Invalid room locomotion segment")
                segments.append((d,t))
            require(0<len(segments)<8,"Room locomotion table extent")
            words([len(segments), *(v for pair in segments for v in pair)])
        for ext, payload in (("bin",model),("ascbin",bytes(control))):
            region = Region(payload)
            files[Path(f"assets/game/post-profile/actor-{actor}.{ext}")] = region, region.sha256()
    return files
