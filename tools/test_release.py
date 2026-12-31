"""Checks the release notes and artifact names for this repository."""
import importlib.util
from pathlib import Path

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("release", HERE / "release.py")
release = importlib.util.module_from_spec(spec)
spec.loader.exec_module(release)


def demo() -> None:
    notes = (HERE / "release-notes.md").read_text(encoding="utf-8")
    assert release.notes_problems(notes, "0.11.0", "0.10.0") == []
    assert release.previous_version(["v0.9.0", "v0.10.0", "v0.11.0"], "0.11.0") == "0.10.0"
    assert release.missing_release_files(["re-evermore-setup", "re-evermore-portable", "re-evermore-linux"],
                                         release.RELEASE_FILES) == []


if __name__ == "__main__":
    demo()
