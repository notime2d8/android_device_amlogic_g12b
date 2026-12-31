#!/usr/bin/env bash
#
# apply.sh - apply the G12B handheld patches to other repos in the source tree.
#
# Run from anywhere inside the source tree (the folder with .repo):
#
#   bash device/amlogic/common/patches/apply.sh status    # what is applied
#   bash device/amlogic/common/patches/apply.sh apply     # apply the default set
#   bash device/amlogic/common/patches/apply.sh remove    # take them out (before repo sync)
#
# Optional patches are left out unless named with --with (comma list):
#   apply.sh apply --with NAME      (none at the moment)
#
# Limit to some projects or patches by adding names:
#   apply.sh apply frameworks/base
#   apply.sh status bionic vendor/lineage
#
# Each patch is applied as a whole or not at all. git apply is tried first,
# then patch(1) with fuzz for small context changes. A patch that still
# doesn't fit is reported as FAILED and skipped; the others are still applied.
#
# After repo sync: run "remove" before syncing, "apply" after.

set -u

PATCH_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# Only patches/android/ holds patches for other repos in the source tree
# (patches/kernel, patches/uboot and patches/gpu are applied by their setup scripts).
ANDROID_DIR="$PATCH_DIR/android"

find_top() {
    local d="$PATCH_DIR"
    while [ "$d" != "/" ]; do
        [ -d "$d/.repo" ] && { echo "$d"; return 0; }
        d="$(dirname "$d")"
    done
    return 1
}
TOP="$(find_top)" || { echo "error: no .repo directory above $PATCH_DIR" >&2; exit 1; }

if [ -t 1 ]; then
    G=$'\e[32m'; Y=$'\e[33m'; R=$'\e[31m'; D=$'\e[2m'; N=$'\e[0m'
else
    G=; Y=; R=; D=; N=
fi

cmd="${1:-status}"; shift || true
WITH=","
FILTER=()
while [ $# -gt 0 ]; do
    case "$1" in
        --with) WITH=",$2,"; shift 2 ;;
        --with=*) WITH=",${1#--with=},"; shift ;;
        *) FILTER+=("$1"); shift ;;
    esac
done

project_of() { sed -n 's/^# Project: *//p' "$1" | head -n1; }
group_of()   { sed -n 's/^# Group: *//p' "$1" | head -n1; }

# Patches without a "# Project:" header take the project from their folder
# (patches/android/<project>/<name>.patch).
project_for() {
    local p; p="$(project_of "$1")"
    if [ -z "$p" ]; then
        p="$(dirname "${1#$ANDROID_DIR/}")"
    fi
    echo "$p"
}

wanted() {
    local f="$1" proj="$2" grp="$3" a
    case "$grp" in
        optional:*) case "$WITH" in *",${grp#optional:},"*) ;; *) return 1 ;; esac ;;
    esac
    [ ${#FILTER[@]} -eq 0 ] && return 0
    for a in "${FILTER[@]}"; do
        [ "$proj" = "$a" ] && return 0
        case "$(basename "$f")" in *"$a"*) return 0 ;; esac
    done
    return 1
}

files_of() { sed -n 's|^diff --git a/.* b/||p' "$1"; }

# A later patch of the same project may change lines this one added, so this
# one no longer reverses on its own. Check it again in a scratch copy of the
# touched files with the later patches taken out first (newest first).
stacked_applied() {
    local dir="$1" f="$2" proj="$3" tmp g p rc=1 later=()
    while IFS= read -r g; do
        [[ "$g" > "$f" ]] && [ "$(project_for "$g")" = "$proj" ] && later+=("$g")
    done < <(find "$ANDROID_DIR" -name '*.patch' | sort)
    [ ${#later[@]} -eq 0 ] && return 1
    tmp="$(mktemp -d)" || return 1
    while IFS= read -r p; do
        [ -f "$dir/$p" ] && { mkdir -p "$tmp/$(dirname "$p")"; cp "$dir/$p" "$tmp/$p"; }
    done < <(for g in "$f" "${later[@]}"; do files_of "$g"; done | sort -u)
    for ((i=${#later[@]}-1; i>=0; i--)); do
        git -C "$tmp" apply -R -p1 "${later[$i]}" >/dev/null 2>&1 \
            || patch -d "$tmp" -p1 -F3 -R -f -s --no-backup-if-mismatch < "${later[$i]}" >/dev/null 2>&1 \
            || true
    done
    git -C "$tmp" apply -R --check -p1 "$f" >/dev/null 2>&1 && rc=0
    rm -rf "$tmp"
    return $rc
}

state() {   # applied | not-applied | fuzz | conflict
    local dir="$1" f="$2" proj="$3"
    if git -C "$dir" apply --check -p1 "$f" >/dev/null 2>&1; then echo not-applied
    elif git -C "$dir" apply -R --check -p1 "$f" >/dev/null 2>&1; then echo applied
    elif patch -d "$dir" -p1 -F3 -R -f -s --dry-run < "$f" >/dev/null 2>&1 \
         && ! patch -d "$dir" -p1 -F3 -f -s --dry-run < "$f" >/dev/null 2>&1; then echo applied
    elif stacked_applied "$dir" "$f" "$proj"; then echo applied
    elif patch -d "$dir" -p1 -F3 -f -s --dry-run < "$f" >/dev/null 2>&1; then echo fuzz
    else echo conflict
    fi
}

ok=0; bad=0
while IFS= read -r f; do
    proj="$(project_for "$f")"
    grp="$(group_of "$f")"; grp="${grp:-required}"
    wanted "$f" "$proj" "$grp" || continue
    dir="$TOP/$proj"
    name="${f#$ANDROID_DIR/}"
    if [ ! -d "$dir" ]; then
        printf '%sMISSING%s  %s (no %s)\n' "$R" "$N" "$name" "$proj"; bad=$((bad+1)); continue
    fi
    st="$(state "$dir" "$f" "$proj")"
    case "$cmd" in
        status|check)
            case "$st" in
                applied)     printf '%sapplied%s      %s\n' "$G" "$N" "$name" ;;
                not-applied) printf 'not applied  %s %s[%s]%s\n' "$name" "$D" "$grp" "$N" ;;
                fuzz)        printf '%sfits (fuzz)%s  %s %s[%s]%s\n' "$Y" "$N" "$name" "$D" "$grp" "$N" ;;
                conflict)    printf '%sCONFLICT%s     %s (would not apply)\n' "$R" "$N" "$name"; bad=$((bad+1)) ;;
            esac ;;
        apply)
            case "$st" in
                applied) printf '%salready%s      %s\n' "$D" "$N" "$name" ;;
                not-applied)
                    if git -C "$dir" apply -p1 --whitespace=nowarn "$f"; then
                        printf '%sapplied%s      %s\n' "$G" "$N" "$name"; ok=$((ok+1))
                    else printf '%sFAILED%s       %s\n' "$R" "$N" "$name"; bad=$((bad+1)); fi ;;
                fuzz)
                    if patch -d "$dir" -p1 -F3 -f -s --no-backup-if-mismatch < "$f"; then
                        printf '%sapplied%s      %s %s(with fuzz: review git -C %s diff)%s\n' "$Y" "$N" "$name" "$D" "$proj" "$N"; ok=$((ok+1))
                    else printf '%sFAILED%s       %s\n' "$R" "$N" "$name"; bad=$((bad+1)); fi ;;
                conflict) printf '%sFAILED%s       %s (does not fit this tree; skipped)\n' "$R" "$N" "$name"; bad=$((bad+1)) ;;
            esac ;;
        remove)
            if [ "$st" != applied ]; then printf '%snot applied%s  %s\n' "$D" "$N" "$name"; continue; fi
            if git -C "$dir" apply -R -p1 "$f" 2>/dev/null \
               || patch -d "$dir" -p1 -F3 -R -f -s --no-backup-if-mismatch < "$f"; then
                printf 'removed      %s\n' "$name"; ok=$((ok+1))
            else printf '%sFAILED%s       %s\n' "$R" "$N" "$name"; bad=$((bad+1)); fi ;;
        *) echo "usage: $0 status|apply|remove [--with NAME] [project|patch ...]" >&2; exit 2 ;;
    esac
done < <(if [ "$cmd" = remove ]; then order=-r; else order=; fi
         find "$ANDROID_DIR" -name '*.patch' | sort $order)

[ "$cmd" = apply ] || [ "$cmd" = remove ] && echo "done: $ok changed, $bad failed"
[ $bad -eq 0 ]
