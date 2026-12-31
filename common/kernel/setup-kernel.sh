#!/usr/bin/env bash
#
# setup-kernel.sh - download the Android Common Kernel android17-6.18, apply
# patches/kernel and install Arm's Mali kernel driver.
#
# Run from anywhere inside the source tree (the folder with .repo):
#
#   bash device/amlogic/common/kernel/setup-kernel.sh [options] [MALI_DOWNLOADS]
#
#   --dir DIR      kernel folder (default kernel/amlogic/amlogic-6.18)
#   --branch B     ACK branch (default android17-6.18); a new clone then takes
#                  its newest commit instead of the pinned one
#   --commit SHA   ACK commit for a new clone (default: ACK_COMMIT below, the one
#                  patches/kernel was made for)
#   --url URL      ACK git URL (default https://android.googlesource.com/kernel/common)
#   --sync         fetch the newest commit of the ACK branch and apply all
#                  patches again on top of it (old tree kept as tag max3pro-prev)
#   --no-mali      don't install the Mali driver (build.sh does it when needed)
#   --status       list which patches are applied, change nothing
#
# MALI_DOWNLOADS: the folder with Arm's r51p0 downloads, passed on to
# gpu/setup-mali.sh --kernel (default: $MALI_DOWNLOADS or
# gpu/mali-backup).
#
# Each patch becomes a commit on the "max3pro" branch, marked with the patch's name
# and hash. When patches/kernel changes, the branch is rewound to the last commit
# that still matches. A patch that doesn't apply stops the script.

set -u
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DEVICE_DIR="$(dirname "$HERE")"

die() { echo "setup-kernel.sh: $*" >&2; exit 1; }

find_top() {
    local d=$1
    while [ ! -d "$d/.repo" ] && [ "$d" != / ]; do d=$(dirname "$d"); done
    [ -d "$d/.repo" ] && echo "$d"
}
TOP=$(find_top "$(pwd)") || TOP=$(find_top "$HERE") || die "run this inside the LineageOS source tree"

KDIR=kernel/amlogic/amlogic-6.18
BRANCH=android17-6.18
# Move this together with patches/kernel (after --sync and a tested build)
ACK_COMMIT=33175eca42d7f5ed0ec11d59a405a97ac5cbbad1
URL=https://android.googlesource.com/kernel/common
MALI=true STATUS=false SYNC=false MALI_SRC=""
while [ $# -gt 0 ]; do
    case $1 in
        --dir) KDIR=$2; shift 2 ;;
        --branch) BRANCH=$2; ACK_COMMIT=""; shift 2 ;;
        --commit) ACK_COMMIT=$2; shift 2 ;;
        --url) URL=$2; shift 2 ;;
        --no-mali) MALI=false; shift ;;
        --status) STATUS=true; shift ;;
        --sync) SYNC=true; shift ;;
        -h|--help) sed -n '2,/^$/p' "$0"; exit 0 ;;
        -*) die "unknown option $1" ;;
        *) MALI_SRC=$1; shift ;;
    esac
done
case $KDIR in /*) ;; *) KDIR=$TOP/$KDIR ;; esac

PATCHES=("$HERE"/../patches/kernel/*.patch)
[ -f "${PATCHES[0]}" ] || die "no patches in $HERE/../patches/kernel"

# The patch's subject, with a wrapped Subject: header joined into one line
subject() {
    awk '/^Subject: /{sub(/^Subject: (\[PATCH[^]]*\] )?/,""); s=$0; while ((getline l) > 0 && l ~ /^ /) s=s l; print s; exit}' "$1"
}
# Which patch file a commit came from: a "Max3pro-Patch: <file> <hash>"
# trailer, the hash of the file's content (so a patch that was changed under
# the same name is noticed)
patch_id() { echo "$(basename "$1") $(git hash-object "$1" | cut -c1-12)"; }
commit_id() { git -C "$KDIR" log -1 --format='%(trailers:key=Max3pro-Patch,valueonly,separator=%x20)' "$1"; }

# ---- the ACK source ----
if [ ! -d "$KDIR/.git" ]; then
    [ "$STATUS" = true ] && die "$KDIR is not there yet"
    [ -e "$KDIR" ] && die "$KDIR exists but is not a git clone; move it away first"
    echo "==== cloning $URL ${ACK_COMMIT:-$BRANCH} -> $KDIR (shallow) ===="
    if [ -n "$ACK_COMMIT" ]; then
        # Fetched into a temporary folder: a failed download leaves no half-made $KDIR
        rm -rf "$KDIR.tmp"
        mkdir -p "$KDIR.tmp"
        git -C "$KDIR.tmp" init -q &&
            git -C "$KDIR.tmp" remote add origin "$URL" &&
            git -C "$KDIR.tmp" fetch --depth 1 origin "$ACK_COMMIT" &&
            git -C "$KDIR.tmp" -c advice.detachedHead=false checkout -q FETCH_HEAD ||
            die "could not fetch ACK commit $ACK_COMMIT"
        mv "$KDIR.tmp" "$KDIR"
    else
        git clone --depth 1 -b "$BRANCH" "$URL" "$KDIR" || die "git clone failed"
    fi
    git -C "$KDIR" tag -f max3pro-base HEAD >/dev/null
    git -C "$KDIR" checkout -q -b max3pro || die "git checkout failed"
fi
BASE=$(git -C "$KDIR" rev-parse -q --verify max3pro-base) || die "$KDIR has no max3pro-base tag (not made by this script?)"
git -C "$KDIR" config user.name >/dev/null || git -C "$KDIR" config user.name "Max 3 Pro device tree"
git -C "$KDIR" config user.email >/dev/null || git -C "$KDIR" config user.email "max3pro@localhost"

echo "kernel: $KDIR"
echo "base:   $(git -C "$KDIR" log -1 --format='%h %s (%cd)' --date=short "$BASE")"

# ---- --sync: move the base to the newest ACK commit ----
# The old state is kept as the tags max3pro-prev and max3pro-base-prev.
if [ "$SYNC" = true ]; then
    [ "$STATUS" = true ] && die "--sync and --status don't go together"
    [ -z "$(git -C "$KDIR" status --porcelain --untracked-files=no)" ] || \
        die "$KDIR has uncommitted changes; commit or reset them, then run this again"
    echo "==== fetching $URL $BRANCH ===="
    git -C "$KDIR" fetch -q --depth 1 "$URL" "refs/heads/$BRANCH" || die "git fetch failed"
    NEW=$(git -C "$KDIR" rev-parse FETCH_HEAD)
    if [ "$NEW" = "$BASE" ]; then
        echo "ACK: already at the newest $BRANCH commit"
    else
        echo "ACK:    $(git -C "$KDIR" log -1 --format='%h %s (%cd)' --date=short "$NEW")"
        git -C "$KDIR" tag -f max3pro-prev HEAD >/dev/null
        git -C "$KDIR" tag -f max3pro-base-prev "$BASE" >/dev/null
        git -C "$KDIR" tag -f max3pro-base "$NEW" >/dev/null
        git -C "$KDIR" reset -q --hard "$NEW" || die "git reset failed"
        BASE=$NEW
        echo "rebasing all patches onto it (the old tree: tag max3pro-prev)"
    fi
fi

# ---- which patches are in ----
# Keep the commits that match patches/ from the start and rewind the rest. Untracked
# files (the Mali driver) are not touched.
mapfile -t HAVE < <(git -C "$KDIR" rev-list --reverse "$BASE..HEAD")
keep=0
while [ $keep -lt ${#HAVE[@]} ] && [ $keep -lt ${#PATCHES[@]} ] &&
      [ "$(commit_id "${HAVE[$keep]}")" = "$(patch_id "${PATCHES[$keep]}")" ]; do
    keep=$((keep + 1))
done
if [ "$STATUS" = true ]; then
    for i in "${!PATCHES[@]}"; do
        if [ $i -lt $keep ]; then echo "applied      $(basename "${PATCHES[$i]}")"
        else echo "not applied  $(basename "${PATCHES[$i]}")"; fi
    done
    [ $keep -lt ${#HAVE[@]} ] && echo "($(( ${#HAVE[@]} - keep )) commit(s) after these don't match patches/ and get rewound)"
    exit 0
fi
if [ $keep -lt ${#HAVE[@]} ]; then
    [ -z "$(git -C "$KDIR" status --porcelain --untracked-files=no)" ] || \
        die "$KDIR has uncommitted changes; commit or reset them, then run this again"
    if [ $keep -eq 0 ]; then TO=$BASE; else TO=${HAVE[$((keep - 1))]}; fi
    echo "rewinding the kernel branch to patch $keep (patches/ changed after it)"
    git -C "$KDIR" reset -q --hard "$TO" || die "git reset failed"
fi

# ---- the patches ----
n_new=0
for p in "${PATCHES[@]:$keep}"; do
    name=$(basename "$p")
    subj=$(subject "$p")
    [ -z "$(git -C "$KDIR" status --porcelain --untracked-files=no)" ] || \
        die "$KDIR has uncommitted changes; commit or reset them, then run this again"
    if git -C "$KDIR" am -q --keep-cr "$p" >/dev/null 2>&1; then
        git -C "$KDIR" commit -q --amend --no-edit --trailer "Max3pro-Patch: $(patch_id "$p")"
        echo "applied      $name"
    else
        git -C "$KDIR" am --abort 2>/dev/null
        # Fall back to patch(1) with fuzz for small context changes in a
        # newer ACK; review those commits (git show) before building.
        if patch -d "$KDIR" -p1 -F3 -s -f --dry-run < "$p" >/dev/null 2>&1 &&
           patch -d "$KDIR" -p1 -F3 -s -f --no-backup-if-mismatch < "$p" >/dev/null 2>&1 &&
           [ -z "$(git -C "$KDIR" ls-files -o --exclude-standard -- '*.rej' '*.orig')" ]; then
            # Only the files this patch touches: the Mali driver lives
            # in the same tree as untracked files and must stay out
            git -C "$KDIR" add -A -- $(sed -nE 's#^diff --git a/(.*) b/.*#\1#p' "$p" | sort -u)
            git -C "$KDIR" commit -q -m "$subj" -m "(applied with fuzz by setup-kernel.sh from $name)" \
                --trailer "Max3pro-Patch: $(patch_id "$p")"
            echo "applied      $name (with fuzz: git -C $KDIR show HEAD)"
        else
            git -C "$KDIR" reset -q --hard
            # Remove what patch(1) created, nothing else (the Mali driver)
            git -C "$KDIR" clean -q -fd -- $(sed -nE 's#^diff --git a/(.*) b/.*#\1#p' "$p" | sort -u) \
                $(git -C "$KDIR" ls-files -o --exclude-standard -- '*.rej' '*.orig')
            echo
            echo "FAILED       $name"
            echo "  It does not fit this ACK revision; the tree stops before it."
            echo "  See what fails:  patch -d $KDIR -p1 --dry-run < $p"
            if git -C "$KDIR" rev-parse -q --verify max3pro-prev >/dev/null &&
               [ "$SYNC" = true ]; then
                echo "  Back to the tree before --sync:"
                echo "    git -C $KDIR tag -f max3pro-base max3pro-base-prev && git -C $KDIR reset --hard max3pro-prev"
            fi
            exit 1
        fi
    fi
    n_new=$((n_new + 1))
done
echo "patches: $n_new new, $(git -C "$KDIR" rev-list --count "$BASE..HEAD") in total"

# ---- Mali r51p0 kernel driver ----
if [ "$MALI" = true ]; then
    if grep -q "r51p0-00eac0" "$KDIR/drivers/gpu/arm/midgard/Kbuild" 2>/dev/null &&
       grep -q "hrtimer_setup" "$KDIR/drivers/gpu/arm/midgard/mali_kbase_js.c" 2>/dev/null; then
        echo "mali: r51p0 already installed"
    else
        MALI_SRC=${MALI_SRC:-${MALI_DOWNLOADS:-"$DEVICE_DIR/gpu/mali-backup"}}
        echo "==== Mali r51p0 kernel driver ===="
        MAX3PRO_KDIR=$KDIR bash "$DEVICE_DIR/gpu/setup-mali.sh" --kernel --no-android "$MALI_SRC" || \
            die "gpu/setup-mali.sh failed"
    fi
fi

echo
echo "Done. Build with:  device/amlogic/common/build.sh -k   (kernel, boot.img, recovery.img)"
