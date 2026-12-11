#!/bin/sh
# Prepare a rebase onto an official Linux tag. Resolving conflicts is manual.
set -eu
TAG=${1:?usage: tools/rebase-to.sh v7.3.8}
OLD=${2:-8cdeaa50eae8dad34885515f62559ee83e7e8dda}
BRANCH=rebase-${TAG#v}
git fetch origin main
git rev-parse --verify "$TAG^{commit}" >/dev/null
git checkout -B "$BRANCH" "$TAG"
echo "commits above $OLD:" $(git rev-list --count "$OLD"..origin/main)
echo "files above $OLD:" $(git diff --name-only "$OLD"..origin/main | wc -l)
echo "next: git rebase --onto $BRANCH $OLD origin/main"
