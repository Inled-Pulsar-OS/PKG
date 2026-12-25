#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Pulsar OS Flashback Machine (formerly Time Machine): launcher. The snapshots themselves are managed by
`pulsaros-snapshot`; this is only its window."""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from ui.app import main  # noqa: E402

if __name__ == '__main__':
    sys.exit(main())
