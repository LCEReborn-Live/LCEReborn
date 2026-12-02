#!/usr/bin/env python3
"""Command-line entry point for the standalone release-banner generator."""

from pathlib import Path
import runpy


if __name__ == "__main__":
    runpy.run_path(Path(__file__).resolve().parents[1] / "tools/release-banner/banner.py", run_name="__main__")
