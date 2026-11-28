# SPDX-License-Identifier: GPL-3.0-or-later
"""Resolve the same KDE tool across distribution executable naming conventions."""
from pathlib import Path
import shutil

QDBUS = next((path for name in ('qdbus6', 'qdbus-qt6', '/usr/lib64/qt6/bin/qdbus', '/usr/lib/qt6/bin/qdbus')
              if (path := shutil.which(name))), 'qdbus6')
