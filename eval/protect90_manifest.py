#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Extract only episode IDs and fault-type labels from the PROTECT-90 metadata CSV."""

from __future__ import annotations

import argparse
import csv
from pathlib import Path


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("labels_csv", type=Path)
    parser.add_argument("ids_csv", type=Path)
    args = parser.parse_args()
    with args.labels_csv.open(newline="", encoding="utf-8") as source, args.ids_csv.open(
        "w", newline="", encoding="utf-8"
    ) as target:
        reader = csv.DictReader(source)
        if not {"sample_id", "sc_type"}.issubset(reader.fieldnames or []):
            raise ValueError("PROTECT-90 labels are missing sample_id or sc_type")
        writer = csv.writer(target)
        writer.writerow(["id", "label"])
        count = 0
        for row in reader:
            writer.writerow([row["sample_id"], row["sc_type"]])
            count += 1
    print(f"{count} episode IDs and fault-type labels")


if __name__ == "__main__":
    main()
