#!/usr/bin/env bash
# Downloads the contest modules from their own release page (tag contest-modules) into work/contest.
set -u
mkdir -p work/contest work/zips
gh release download contest-modules -R "$GITHUB_REPOSITORY" -p 'OpenLogBook-Contest-*.zip' -D work/zips
for z in work/zips/*.zip; do unzip -qo "$z" '*.dll' -d work/contest; done
ls -la work/contest
