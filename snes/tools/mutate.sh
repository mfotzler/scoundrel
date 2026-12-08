#!/bin/sh
# The mutation gate: tools/mutate.mjs applies every wrong rule in tools/mutants.tsv to a copy of the
# tree and runs it through the host tests. See that file for why the port gets its own generator.
set -eu
exec node "$(CDPATH= cd -- "$(dirname -- "$0")" && pwd -P)/mutate.mjs" "$@"
