"""Limit a multi-day headless stay to two independently writable installations."""

from collections import deque
from contextlib import contextmanager, ExitStack
import os
from pathlib import Path
import shutil
from tempfile import TemporaryDirectory


@contextmanager
def installation(root, package, prefix):
    """Dispose of one private installation when its last consumer finishes."""
    base = Path(root).resolve(strict=True)
    with TemporaryDirectory(prefix=prefix, dir=base) as directory:
        folder = Path(directory)
        if folder.resolve(strict=True) != folder or folder.parent != base:
            raise RuntimeError("Unexpected temporary installation path")
        shutil.copytree(package / "assets", folder / "assets", copy_function=os.link)
        yield folder


@contextmanager
def stay_installations(root, package):
    """Keep the live process and its donor until the caller verifies both saves."""
    recent = deque()
    with ExitStack() as lifetime:
        def fresh(day, revisit):
            if len(recent) == 2:
                recent.popleft().close()
            lease = lifetime.enter_context(ExitStack())
            recent.append(lease)
            prefix = "continue-" if revisit else f"day-{day:02d}-"
            return lease.enter_context(installation(root, package, prefix))

        yield fresh
