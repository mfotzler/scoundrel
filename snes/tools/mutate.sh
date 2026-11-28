#!/bin/sh
# Prove the tests can fail: apply each mutant in tools/mutants.tsv to the rules one at a time and
# confirm the host tests say no. Stryker has no 65816 mutant generator, so the C port gets no
# mutation gate for free, and this is the substitute: a checked in list of wrong rules.
#
# Mutants are applied to a copy of the tree. A mutant applied to src/ is a mutated specification.
# Every mutant is built and run through the same make test gate the rules are tested by.
set -u

root=$(CDPATH= cd -- "$(dirname -- "$0")"/.. && pwd -P)
build=$(mktemp -d "${TMPDIR:-/tmp}/scoundrel-mutants.XXXXXX")
trap 'rm -rf "$build"' EXIT INT TERM

# Every mutant needs a build directory that make can drive: sources, tests, scenarios and all.
cp -R "$root"/src "$root"/tests "$root"/Makefile "$build"
if [ -f "$root/fixtures/cases.txt" ]; then
  mkdir -p "$build/fixtures"
  cp "$root/fixtures/cases.txt" "$build/fixtures"
fi

# The build directory is the copy, so the source tree has to stay as it was.
before=$(find "$root/src" "$root/tests" -type f -exec sha256sum {} + | sort | sha256sum)

# timeout keeps a mutant that loops forever from hanging the run.
runner=
if command -v timeout >/dev/null; then runner="timeout 30"; fi

mutants=0
survived=0
# tools/mutants.tsv: name, sed expression, path to mutate. Tabs only, one mutant per line.
while IFS='	' read -r name body target; do
  [ -n "$name" ] || continue
  mutants=$((mutants + 1))

  rm -rf "$build"/src "$build"/tests
  cp -R "$root"/src "$root"/tests "$build"
  sed -i "$body" "$build/$target"
  if diff -q "$build/$target" "$root/$target" >/dev/null; then
    echo "SURVIVED  $name (the sed matched nothing)"
    survived=$((survived + 1))
    continue
  fi
  if $runner make -C "$build" test CC="${CC:-cc}" >/dev/null 2>&1; then
    echo "SURVIVED  $name"
    survived=$((survived + 1))
  else
    echo "killed    $name"
  fi
done <"$root/tools/mutants.tsv"

echo "$survived of $mutants mutants survived"

after=$(find "$root/src" "$root/tests" -type f -exec sha256sum {} + | sort | sha256sum)
if [ "$before" != "$after" ]; then
  echo "the source tree changed during the run"
  exit 1
fi
[ "$survived" -eq 0 ]
