# SPDX-FileCopyrightText: 2026 Jan Kleinert <jan.kleinert@dlr.de>
#
# SPDX-License-Identifier: MPL-2.0

"""The `grunk` command-line entry point (installed as a console script - see
pyproject.toml's [project.scripts]). Deliberately structured as one top-level
command with subcommands from day one, rather than a single-purpose script (e.g.
`grunk-codegen`), so future grunk CLI features have a home without introducing a
new top-level script each time - `codegen` was the first; `plugin` (see
cli_plugin.py) inspects installed plugins."""

from __future__ import annotations

import argparse
import sys

from . import __version__
from . import cli_plugin

# codegen needs libclang's Python bindings and PyYAML (the optional `codegen` extra), a
# plugin developer's tool that a grunk installation for running recipes does not carry
# (the conda package leaves it out) - every other subcommand must keep working without it.
try:
    from .codegen import generate as codegen_generate
except ImportError as _exc:
    codegen_generate = None
    _codegen_import_error: ImportError | None = _exc
else:
    _codegen_import_error = None


def _codegen_unavailable(args: argparse.Namespace) -> int:
    print(
        f"grunk codegen is not available: {_codegen_import_error}\n"
        "It needs libclang's Python bindings and PyYAML: `pip install 'grunk[codegen]'`, or in a\n"
        "pixi workspace, `libclang = \">=18.1.1,<19\"` and `pyyaml` under [pypi-dependencies].",
        file=sys.stderr,
    )
    return 1


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(prog="grunk", description=__doc__)
    parser.add_argument("--version", action="version", version=f"%(prog)s {__version__}")

    subparsers = parser.add_subparsers(dest="command", required=True)

    codegen_help = "Generate a grunk plugin's registration code from a config.yml (see grunk.codegen)."
    if codegen_generate is not None:
        codegen_parser = subparsers.add_parser(
            "codegen", help=codegen_help, description=codegen_generate.__doc__
        )
        # Reuses grunk.codegen.generate's own flag definitions rather than
        # redeclaring them here - see generate.add_arguments/generate.run.
        codegen_generate.add_arguments(codegen_parser)
        codegen_parser.set_defaults(func=codegen_generate.run)
    else:
        codegen_parser = subparsers.add_parser("codegen", help=codegen_help + " (needs libclang)")
        codegen_parser.add_argument("args", nargs=argparse.REMAINDER, help=argparse.SUPPRESS)
        codegen_parser.set_defaults(func=_codegen_unavailable)

    cli_plugin.add_parser(subparsers)

    return parser


def main() -> int:
    parser = build_parser()
    args = parser.parse_args()
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main())
