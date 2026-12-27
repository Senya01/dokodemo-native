"""Run native conversation checks using the font in this build's shipped DATA.BP."""
import argparse
import mmap
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

from extract_bpar import BparArchive
from iso_reader import Region


def check(game: Path, executable: Path, inventory: bool, title=False, fallback_all=False, answers=None, quiz=None,
          catalog=None, invitation=None, sleep=None, categories=None, readings=None, rumors=None,
          outing_gifts=False, home_offers=None, actor_gifts=None, earned_trips=None, trip_series=None,
          familiar_trips=None, meetings=None, guest_topics=None, travel_periods=None, capacity=None, vm_branches=None,
          vm_situations=None, roster_sweep=None, roster_history=False):
    data = game / "assets/iso/PSP_GAME/USRDIR/data/DATA.BP"
    assets = game / "assets/game"
    with TemporaryDirectory(prefix="dokodemo-xft-") as temporary:
        font = Path(temporary) / "FONT.XFT"
        with data.open("rb") as stream, mmap.mmap(stream.fileno(), 0, access=mmap.ACCESS_READ) as mapped:
            disc = BparArchive(Region(mapped), alignment=2048)
            package = BparArchive(disc.payload(disc.by_name("DATA.BPM")))
            resource = package.payload(package.by_name("FONT/FONT.XFT"))
            font.write_bytes(resource.read(0, resource.size))
        args = [assets, font, temporary] if inventory else [assets / ("title" if title else "post-profile"), font]
        if fallback_all:
            args.append("--fallback-all")
        if outing_gifts:
            args.append("--outing-gifts")
        if answers is not None:
            args.extend(["--fallback-answers", str(answers)])
        if quiz:
            args.extend(["--quiz-answers", quiz])
        if roster_history:
            args.append("--roster-history")
        if roster_sweep is not None:
            args.extend(["--roster-sweep", roster_sweep])
        if vm_situations is not None:
            args.extend(["--vm-situations", str(vm_situations)])
        if vm_branches is not None:
            args.extend(["--vm-branches", str(vm_branches)])
        if catalog is not None:
            args.extend(["--catalog", str(catalog)])
        if invitation is not None:
            args.extend(["--invitation", str(invitation)])
        if sleep is not None:
            args.extend(["--sleep", str(sleep)])
        if categories is not None:
            args.extend(["--categories", str(categories)])
        if capacity is not None:
            args.extend(["--capacity", str(capacity)])
        if readings is not None:
            args.extend(["--readings", str(readings)])
        if rumors is not None:
            args.extend(["--rumors", str(rumors)])
        if actor_gifts is not None:
            args.extend(["--actor-gifts", str(actor_gifts)])
        if home_offers is not None:
            args.extend(["--home-offers", str(home_offers)])
        if earned_trips is not None:
            args.extend(["--earned-trips", str(earned_trips)])
        if trip_series is not None:
            args.extend(["--trip-series", str(trip_series)])
        if familiar_trips is not None:
            args.extend(["--familiar-trips", str(familiar_trips)])
        if meetings is not None:
            args.extend(["--meetings", str(meetings)])
        if guest_topics is not None:
            args.extend(["--guest-topics", str(guest_topics)])
        if travel_periods is not None:
            args.extend(["--travel-periods", str(travel_periods)])
        flags = getattr(subprocess, "CREATE_NO_WINDOW", 0)
        result = subprocess.run([executable, *args], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                creationflags=flags)
        sys.stdout.buffer.write(result.stdout)
        sys.stdout.buffer.flush()
        result.check_returncode()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path)
    parser.add_argument("executable", type=Path)
    parser.add_argument("--inventory", action="store_true")
    parser.add_argument("--title", action="store_true")
    roster = parser.add_mutually_exclusive_group()
    roster.add_argument("--vm-situations", type=int, choices=(1, 4))
    roster.add_argument("--vm-branches", type=int, choices=range(5))
    roster.add_argument("--roster-history", action="store_true")
    roster.add_argument("--roster-sweep", metavar="ACTOR[:RANK]")
    roster.add_argument("--fallback-all", action="store_true")
    roster.add_argument("--outing-gifts", action="store_true")
    roster.add_argument("--fallback-answers", type=int, choices=range(5))
    roster.add_argument("--quiz-answers", choices=("zero", "seeded"))
    roster.add_argument("--catalog", type=int, choices=range(5))
    roster.add_argument("--invitation", type=int, choices=range(5))
    roster.add_argument("--sleep", type=int, choices=range(5))
    roster.add_argument("--categories", type=int, choices=range(5))
    roster.add_argument("--capacity", type=int, choices=range(5))
    roster.add_argument("--readings", type=int, choices=range(5))
    roster.add_argument("--rumors", type=int, choices=range(5))
    roster.add_argument("--actor-gifts", type=int, choices=range(1,5))
    roster.add_argument("--home-offers", type=int, choices=range(5))
    roster.add_argument("--earned-trips", type=int, choices=range(5))
    roster.add_argument("--trip-series", type=int, choices=range(5))
    roster.add_argument("--familiar-trips", type=int, choices=range(5))
    roster.add_argument("--meetings", type=int, choices=range(5))
    roster.add_argument("--guest-topics", type=int, choices=range(5))
    roster.add_argument("--travel-periods", type=int, choices=range(5))
    args = parser.parse_args()
    check(args.game.resolve(), args.executable.resolve(), args.inventory, args.title, args.fallback_all,
          args.fallback_answers, args.quiz_answers, args.catalog, args.invitation, args.sleep, args.categories,
          args.readings, args.rumors, args.outing_gifts, args.home_offers, args.actor_gifts,
          args.earned_trips, args.trip_series, args.familiar_trips, args.meetings, args.guest_topics,
          args.travel_periods, args.capacity, args.vm_branches, args.vm_situations, args.roster_sweep, args.roster_history)
