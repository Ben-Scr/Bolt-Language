#!/usr/bin/env python3
"""Verify the extracted Windows x64 SDK."""
import sys
from desktop_sdk_archive import main

if __name__ == "__main__":
    if sys.platform != "win32":
        sys.exit("Run the extracted Windows compiler on Windows")
    main(expected_root="Bolt-Windows-x64")
