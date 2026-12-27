"""Build the coverage map from the feature inventory and a single Windows run."""
import argparse
from collections import Counter
from hashlib import sha256
import json
from pathlib import Path

from native_code_inventory import collect_code
from native_verification import ROOT, load_json, verification
from render_native_status_images import (
    acceptance_counts, badge_svg, code_badge_svg, format_progress_percent, map_badge_svg, map_svg,
)

STATUSES = {"missing", "basic", "exact"}
PLACEHOLDER = "__NATIVE_COVERAGE_DATA__"
RUN = ROOT / "docs/native-run.json"


def case_layout(tests):
    columns = [
        ("Talk", "resume-talk"), ("Lesson", "resume-lesson"), ("Types", "lesson-categories"),
        ("Full", "vocabulary-capacity"), ("Edit", "reading-confirmation"),
        ("Load", "reading-resume"), ("Place", "location-lesson"),
        ("Series", "room-continuity"), ("Diary", "diary-evening"), ("Dates", "catalog"), ("Rumor", "rumors"),
        ("Night", "room-night"), ("Wake", "room-wake"), ("Invites", "room-invitations"),
        ("Letters", "room-letters"), ("Ending", "ending"), ("Answers", "answers"),
        ("Replies", "invitation-answers"), ("Dreams", "sleep-replies"), ("Trip", "home-offers"),
        ("Gift", "outing-gifts"), ("Unlock", "earned-trips"), ("Visit", "place-revisits"),
        ("Tour", "trip-series"), ("Known", "familiar-trips"), ("Hours", "travel-periods"),
        ("Jobs", "scene-jobs"),
        ("Meet", "friends-menu"), ("Long", "long-session"),
        ("Ask", "first-questions"), ("Guest", "visitors"), ("Topics", "guest-topics"),
    ]
    actors = ("Toro", "Robo", "Usagi", "Inu", "Kaeru")
    matrix, remaining = [], set(tests)
    for actor in actors:
        names = [f"game-{actor.lower()}-{key}" for _, key in columns]
        if not set(names) <= remaining:
            raise ValueError(f"Incomplete companion matrix for {actor}")
        remaining.difference_update(names)
        matrix.append({"title": actor, "tests": names})
    prefixes = tuple(f"game-{actor.lower()}-" for actor in actors)
    others = []
    for label, group in (
        ("Companions", {t for t in remaining if t.startswith(prefixes)}),
        ("Game and platform", {t for t in remaining if t.startswith("game-") and not t.startswith(prefixes)}),
        ("Build and components", {t for t in remaining if not t.startswith("game-")}),
    ):
        others.append({"title": label, "tests": sorted(group)})
    return {"columns": [c[0] for c in columns], "actors": matrix, "other": others}


def build(boot=None, record=RUN, local=None):
    data = load_json(ROOT / "docs/native-coverage.json")
    counts = Counter()
    for group in data["groups"]:
        if not group["name"] or not group["items"]:
            raise ValueError("Each group needs a name and at least one item")
        for item in group["items"]:
            if item["status"] not in STATUSES:
                raise ValueError(f"Invalid feature status: {item}")
            if not all(item[field].strip() for field in ("id", "title", "detail", "evidence")):
                raise ValueError(f"Incomplete coverage item: {item}")
            if not (ROOT / item["evidence"]).is_file():
                raise FileNotFoundError(item["evidence"])
            counts[item["status"]] += 1
    data["code"] = collect_code(ROOT, boot)
    plan = load_json(ROOT / "docs/native-acceptance.json")
    run = load_json(record) if record.is_file() else None
    status = verification(ROOT, {"groups": data["groups"]}, plan, run, local)
    status["layout"] = case_layout(status["tests"])
    data["verification"] = status
    passed, checks_total = acceptance_counts(status)
    selectors = next(group["items"] for group in data["code"]["groups"] if group["kind"] == "selectors")
    observed = [row for row in selectors if sum(row["sites"].values())]
    data["progress"] = {
        "script_calls": sum(sum(row["sites"].values()) for row in observed),
        "selectors": len(observed), "direct": sum(bool(row["lines"]) for row in observed),
        "implemented": counts["basic"] + counts["exact"], "exact": counts["exact"],
        "features": sum(counts.values()), "passed": passed, "checks": checks_total,
        "tests": len(status["tests"]), "test_passes": list(status["tests"].values()).count("passed"),
        "stale": bool(status["stale"]), "revision": status["source_revision"],
        "record": run["record_sha256"] if run else None,
    }
    template = (ROOT / "tools/native_coverage.html").read_text(encoding="utf-8")
    if template.count(PLACEHOLDER) != 1:
        raise ValueError("Expected one coverage-data placeholder")
    payload = json.dumps(data, ensure_ascii=False, separators=(",", ":")).replace("<", "\\u003c")
    return template.replace(PLACEHOLDER, payload), counts, data


def readme_text(path: Path, progress: dict, badge: str, overview: str) -> str:
    start = "<!-- native-progress:start -->"
    end = "<!-- native-progress:end -->"
    original = path.read_text(encoding="utf-8")
    if original.count(start) != 1 or original.count(end) != 1 or original.index(start) > original.index(end):
        raise ValueError(f"Expected one native progress block in {path}")
    images = "https://raw.githubusercontent.com/Senya01/dokodemo-native/main/windows/docs"
    interactive = "windows/docs/native-coverage.html"
    badge_version = sha256(badge.encode("utf-8")).hexdigest()[:12]
    map_version = sha256(overview.encode("utf-8")).hexdigest()[:12]
    implemented, exact, features = (progress[key] for key in ("implemented", "exact", "features"))
    passed, checks = progress["passed"], progress["checks"]
    percent = format_progress_percent(passed, checks)
    revision = progress["revision"]
    if progress["stale"]:
        verification_text = "**Windows checks need a fresh run.**"
    else:
        verification_text = (
            f"**{passed}/{checks} Windows requirements passed ({percent}).**\n\n"
            f"[Source {revision[:10]}](https://github.com/Senya01/dokodemo-native/commit/{revision})"
            f" · [Release test log](windows/docs/native-run.json) · "
            f"{progress['test_passes']}/{progress['tests']} tests passed with local inputs, no audio output and no windows."
        )
    generated = (
        f"\n[![Native map progress]({images}/native-map-progress.svg?v={badge_version})]({interactive})\n\n"
        f"**{implemented}/{features} tracked features have a native implementation.** "
        f"Byte-exact within the recorded scope **{exact}/{features}**. {verification_text}\n\n"
        f"[Five companion scripts](windows/docs/PROGRESS.md#full-actor-script-index) contain "
        f"**{progress['script_calls']} GAME calls** to **{progress['selectors']} IDs**. "
        f"The room dispatcher compares **{progress['direct']}/{progress['selectors']}** IDs directly. "
        f"The map links additional controllers and separates static counts from tested behavior.\n\n"
        f"[![Native port tile map]({images}/native-code-map.svg?v={map_version})]({interactive})\n"
    )
    return original[:original.index(start) + len(start)] + generated + original[original.index(end):]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, nargs="?", help="Interactive standalone HTML")
    parser.add_argument("--boot", type=Path, help="Optional original v1.01 BOOT.BIN for a local comparison")
    parser.add_argument("--badge", type=Path)
    parser.add_argument("--code-badge", type=Path)
    parser.add_argument("--overview", type=Path)
    parser.add_argument("--map-badge", type=Path)
    parser.add_argument("--readme", type=Path)
    parser.add_argument("--record", type=Path, default=RUN)
    parser.add_argument("--published", action="store_true", help="Target all tracked images, HTML and root README")
    parser.add_argument("--check", action="store_true", help="Check all requested files and run freshness without writing")
    parser.add_argument("--local-build", type=Path, help="Also compare a configured local Release and its private inputs")
    parser.add_argument("--ctest", type=Path, default="ctest")
    args = parser.parse_args()
    if args.boot and not args.boot.is_file():
        parser.error("--boot must name an existing BOOT.BIN")
    if args.record != RUN and not args.record.is_file():
        parser.error("--record must name a run summary")
    if args.published:
        if any((args.output, args.badge, args.code_badge, args.overview, args.map_badge, args.readme, args.boot)):
            parser.error("--published sets every public destination and uses only the saved BOOT inventory")
        args.output = ROOT / "docs/native-coverage.html"
        args.badge = ROOT / "docs/native-progress.svg"
        args.code_badge = ROOT / "docs/native-code-progress.svg"
        args.overview = ROOT / "docs/native-code-map.svg"
        args.map_badge = ROOT / "docs/native-map-progress.svg"
        args.readme = ROOT.parent / "README.md"
    if not args.output and not args.check:
        parser.error("Choose an HTML output path or --published")
    local = None
    if args.local_build:
        from record_native_run import snapshot
        local = snapshot(args.local_build.resolve(strict=True), ROOT, args.ctest)
    document, _, data = build(args.boot, args.record, local)
    summary = data["progress"]
    status = data["verification"]
    overview = map_svg(data)
    badge = map_badge_svg(summary)
    outputs = [(args.output, document), (args.badge, badge_svg(status)),
               (args.code_badge, code_badge_svg(data["code"])), (args.overview, overview), (args.map_badge, badge)]
    if args.readme:
        outputs.append((args.readme, readme_text(args.readme, summary, badge, overview)))
    changed = []
    for path, content in outputs:
        if path and (not path.is_file() or path.read_text(encoding="utf-8") != content):
            changed.append(path.name)
            if not args.check:
                path.write_text(content, encoding="utf-8", newline="\n")
    print(f"{summary['implemented']}/{summary['features']} features, {summary['exact']} exact. "
          f"{summary['passed']}/{summary['checks']} requirements, "
          f"{summary['test_passes']}/{summary['tests']} CTest checks.")
    for reason in status["stale"]:
        print("Needs recheck.", reason)
    if changed:
        print("Out of date" if args.check else "Updated", ", ".join(changed))
    if args.check and (changed or summary["stale"] or summary["test_passes"] != summary["tests"]):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
