#!/usr/bin/env python3
"""Run the current offline Jupyter report from the submission, without touching its saved outputs."""

import hashlib
import json
import os
from pathlib import Path
import platform
import sys
from tempfile import TemporaryDirectory

import IPython
from IPython.core.interactiveshell import InteractiveShell
from IPython.utils.capture import capture_output
from traitlets.config import Config


class NotebookCheck:
    def __init__(self, path: Path):
        self.path = path
        config = Config()
        config.HistoryManager.hist_file = ":memory:"
        self.shell = InteractiveShell.instance(config=config)
        self.figures = 0

    def _run_cell(self, number: int, cell: dict) -> dict:
        with capture_output() as output:
            result = self.shell.run_cell("".join(cell["source"]), store_history=False)
        if not result.success:
            print(f"Failed cell {number}: {cell['id']}", file=sys.stderr)
            result.raise_error()
        self.figures += sum("image/png" in item.data for item in output.outputs)
        count = len(output.outputs) + bool(output.stdout) + bool(output.stderr)
        return {"cell": number, "id": cell["id"], "status": "passed", "outputs": count}

    def run(self) -> dict:
        if not __debug__:
            raise RuntimeError("Run Python without -O so the notebook assertions are enabled")
        data = self.path.read_bytes()
        cells = json.loads(data)["cells"]
        steps = [self._run_cell(i, c) for i, c in enumerate(cells, start=1) if c["cell_type"] == "code"]
        if not steps:
            raise ValueError("No notebook code found")
        return {
            "notebook": self.path.name,
            "sha256": hashlib.sha256(data).hexdigest(),
            "python": platform.python_version(),
            "ipython": IPython.__version__,
            "cells": len(cells),
            "code_cells": len(steps),
            "embedded_figures": self.figures,
            "tests": steps,
            "measurement_source": self.shell.user_ns["measurement_source"],
            "articles": self.shell.user_ns["examples"],
            "distribution": self.shell.user_ns["distribution"],
            "export": self.shell.user_ns["export"],
        }


if __name__ == "__main__":
    root = Path(__file__).resolve().parents[2]
    os.chdir(root)
    sys.path.insert(0, str(root))
    with TemporaryDirectory() as work:
        os.environ["IPYTHONDIR"] = work
        print(json.dumps(NotebookCheck(root / "1.ipynb").run(), ensure_ascii=False, indent=2))
