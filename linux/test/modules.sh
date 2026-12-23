#!/usr/bin/env bash
# Downloads the newest contest modules from their releases into work/contest.
set -u
mkdir -p work/contest
gh release list -R "$GITHUB_REPOSITORY" -L 100 --json tagName -q '.[].tagName | select(startswith("contest-"))' | while read -r t; do
    n="${t%-*}"; [ -e "work/$n" ] && continue   # the list is newest first
    mkdir "work/$n"; gh release download "$t" -R "$GITHUB_REPOSITORY" -p '*.zip' -D "work/$n" && (cd "work/$n" && unzip -qo ./*.zip) && cp work/"$n"/*.dll work/contest/
done
ls -la work/contest
