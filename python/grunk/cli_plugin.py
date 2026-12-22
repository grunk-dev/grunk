# SPDX-FileCopyrightText: 2026 Jan Kleinert <jan.kleinert@dlr.de>
#
# SPDX-License-Identifier: MPL-2.0

"""`grunk plugin ...`: inspect the plugins installed in this environment, via their
manifests (see grunk/plugin/registry.hpp). Read-only - installing plugins is the
package manager's job.

Needs grunk's compiled extension, which is imported only when one of these
subcommands actually runs, so `grunk codegen` keeps working without it."""

from __future__ import annotations

import argparse
import sys
from collections import Counter


def _plugin_module():
    # Deferred: see this module's own docstring.
    from . import plugin

    return plugin


def _list(args: argparse.Namespace) -> int:
    plugin = _plugin_module()
    print("Searched (in this order):")
    for directory in plugin.search_dirs():
        print(f"  {directory}")
    print()

    manifests, errors = plugin.available_with_errors()
    for error in errors:
        print(f"error: skipped {error.file}: {error.message}", file=sys.stderr)

    if not manifests:
        print("No grunk plugins installed.")
        return 1 if errors else 0

    counts = Counter(m.name for m in manifests)
    width = max(len(m.name) for m in manifests)
    for m in manifests:
        note = "  [DUPLICATE - cannot be loaded by name]" if counts[m.name] > 1 else ""
        print(f"{m.name:<{width}}  {m.version:<10} {m.kind:<6}  {m.manifest_file}{note}")
    return 1 if errors or any(c > 1 for c in counts.values()) else 0


def _info(args: argparse.Namespace) -> int:
    plugin = _plugin_module()
    try:
        m = plugin.find(args.name)
    except RuntimeError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1

    print(f"name:      {m.name}")
    print(f"version:   {m.version}")
    print(f"kind:      {m.kind}")
    print(f"path:      {m.path}{'' if m.path.exists() else '  [MISSING]'}")
    print(f"depends:   {', '.join(m.depends) if m.depends else '-'}")
    print(f"manifest:  {m.manifest_file}")
    print(f"grunk ABI: {plugin.abi()}")
    return 0


def add_parser(subparsers) -> None:
    """Registers the `plugin` subcommand and its own subcommands with the top-level
    `grunk` parser (see cli.py's build_parser)."""
    plugin_parser = subparsers.add_parser(
        "plugin",
        help="Inspect the grunk plugins installed in this environment.",
        description=__doc__,
    )
    plugin_subparsers = plugin_parser.add_subparsers(dest="plugin_command", required=True)

    list_parser = plugin_subparsers.add_parser(
        "list", help="List every installed plugin manifest and where grunk looked for them."
    )
    list_parser.set_defaults(func=_list)

    info_parser = plugin_subparsers.add_parser(
        "info", help="Show the manifest grunk would load for one plugin name."
    )
    info_parser.add_argument("name", help="The plugin's name, as used in a recipe's uses: block.")
    info_parser.set_defaults(func=_info)
