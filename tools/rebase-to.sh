#!/bin/sh
# Prepare a rebase branch onto an official Linux tag. Resolving conflicts is manual.
# Works cleanly in shallow/partial clones as well as full clones, and supports future
# targets such as v7.4.
set -eu

usage() {
	cat <<'EOF'
usage: tools/rebase-to.sh [-n|--dry-run] <target-tag> [old-base] [upstream-remote-url]

Examples:
  tools/rebase-to.sh v7.3.8
  tools/rebase-to.sh v7.4 5c986616994475d0e5f56f22dfddd2fadcd2c07b
  UPSTREAM_REMOTE=https://git.kernel.org/pub/scm/linux/kernel/git/torvalds/linux.git \
    tools/rebase-to.sh v7.4-rc1

Environment:
  UPSTREAM_REMOTE   Fallback Git remote URL used to shallow-fetch <target-tag>
                    if the tag is not already resolved locally. Defaults to
                    linux-stable for vX.Y.Z tags, otherwise Linus's linux.git.
EOF
}

DRY_RUN=0
while [ $# -gt 0 ]; do
	case "$1" in
	-h|--help)
		usage
		exit 0
		;;
	-n|--dry-run)
		DRY_RUN=1
		shift
		;;
	--)
		shift
		break
		;;
	-*)
		echo "error: unknown option: $1" >&2
		usage >&2
		exit 2
		;;
	*)
		break
		;;
	esac
done

TAG=${1:-}
if [ -z "$TAG" ]; then
	usage >&2
	exit 2
fi
OLD=${2:-8cdeaa50eae8dad34885515f62559ee83e7e8dda}
BRANCH=rebase-${TAG#v}

if [ -n "${3:-}" ]; then
	DEFAULT_REMOTE=$3
elif [ -n "${UPSTREAM_REMOTE:-}" ]; then
	DEFAULT_REMOTE=$UPSTREAM_REMOTE
else
	case "$TAG" in
	v[0-9]*.[0-9]*.[0-9]*)
		DEFAULT_REMOTE=https://git.kernel.org/pub/scm/linux/kernel/git/stable/linux.git
		;;
	*)
		DEFAULT_REMOTE=https://git.kernel.org/pub/scm/linux/kernel/git/torvalds/linux.git
		;;
	esac
fi

if [ "$DRY_RUN" -eq 0 ]; then
	git fetch --filter=blob:none origin main
fi

if ! git rev-parse --verify "$TAG^{commit}" >/dev/null 2>&1; then
	echo "Tag $TAG not found locally."
	if [ "$DRY_RUN" -eq 1 ]; then
		echo "dry-run: would run: git fetch --filter=blob:none --depth=1 --no-tags \"$DEFAULT_REMOTE\" \"refs/tags/$TAG:refs/tags/$TAG\""
	else
		git fetch --filter=blob:none --depth=1 --no-tags "$DEFAULT_REMOTE" "refs/tags/$TAG:refs/tags/$TAG"
	fi
fi

if git rev-parse --verify "$OLD^{tree}" >/dev/null 2>&1; then
	FILE_COUNT=$(git diff --name-only "$OLD^{tree}" "origin/main^{tree}" | wc -l)
else
	FILE_COUNT="unknown ($OLD not present locally)"
fi

if git merge-base "$OLD" origin/main >/dev/null 2>&1; then
	COMMIT_COUNT=$(git rev-list --count "$OLD"..origin/main)
	SHALLOW_NOTE=""
else
	COMMIT_COUNT="$(git rev-list --count origin/main) (shallow-truncated)"
	SHALLOW_NOTE="yes"
fi

if [ "$DRY_RUN" -eq 1 ]; then
	echo "dry-run: target tag=$TAG branch=$BRANCH old=$OLD remote=$DEFAULT_REMOTE"
else
	TARGET_SHA=$(git rev-parse --verify "$TAG^{commit}")
	git checkout -B "$BRANCH" "$TARGET_SHA"
	echo "prepared branch $BRANCH at $TAG ($TARGET_SHA)"
fi

echo "commits above $OLD: $COMMIT_COUNT"
echo "files above $OLD: $FILE_COUNT"
if [ -n "$SHALLOW_NOTE" ]; then
	echo "note: $OLD is outside local shallow history; before rebasing run:"
	echo "  git fetch --filter=blob:none --shallow-exclude=$OLD origin main"
fi
echo "next: git rebase --onto $BRANCH $OLD origin/main"
