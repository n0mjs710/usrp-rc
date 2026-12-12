#!/bin/sh
# Every setting in config.c's FIELDS table is in usrp-rc.conf.full, and nothing else.
# Run from the repo root.
set -e
code=$( { grep -oE '^\s+(STR|BOOL|INT|DBL|CHOICE|PORT)\("[a-z-]*",\s*"[a-z_0-9]+"' src/config.c \
            | sed -E 's/.*\("([a-z-]*)",\s*"([a-z_0-9]+)"/\1.\2/'
          grep -oE '^\s+NAMES\("[a-z_]+"' src/config.c | sed -E 's/.*"([a-z_]+)"/events.\1/'
          echo external.dir; echo dtmf.read_00; } | sort -u)
full=$(awk '
    /^#?\[[a-z-]+\]/ { s = $0; gsub(/[#\[\] ]/, "", s); next }
    /^#?[a-z_0-9]+ *=/ { k = $0; sub(/^#/, "", k); sub(/ *=.*/, "", k); print s "." k }
' usrp-rc.conf.full | grep -vE '^(messages|macros|schedule)\.|^external\.wx$' | sort -u)
missing=$(printf '%s\n' "$code" | grep -vxF "$full" || true)
extra=$(printf '%s\n' "$full" | grep -vxF "$code" || true)
[ -z "$missing" ] && [ -z "$extra" ] && { echo "usrp-rc.conf.full: every setting, OK"; exit 0; }
[ -n "$missing" ] && echo "usrp-rc.conf.full is missing:" && printf '  %s\n' $missing
[ -n "$extra" ] && echo "usrp-rc.conf.full has unknown:" && printf '  %s\n' $extra
exit 1
