#!/bin/bash
set -euo pipefail

[[ "$GITHUB_REF" == refs/heads/main && $(git rev-parse HEAD) == "$GITHUB_SHA" ]] || exit 1
tag="v$VERSION"
mac=dist/BP-Align-macOS-arm64.pkg
win=dist/BP-Align-Windows-x64.exe
[[ -s "$mac" && -s "$win" ]] || { echo "Both installers are required" >&2; exit 1; }

if git show-ref --verify --quiet "refs/tags/$tag"; then
    [[ $(git rev-parse "$tag^{commit}") == "$GITHUB_SHA" ]] || {
        echo "$tag already belongs to another commit" >&2
        exit 1
    }
    if [[ $(gh release view "$tag" --json isDraft --jq .isDraft) == false ]]; then
        echo "$tag is already published"
        exit 0
    fi
fi

# A slower build must not displace a newer version from the download links.
published=$(gh api --paginate "repos/$GITHUB_REPOSITORY/releases" \
    --jq '.[] | select(.draft == false and .prerelease == false) | .tag_name')
latest=true
if [[ $(printf '%s\n' "$published" "$tag" | sort -V | tail -1) != "$tag" ]]; then
    latest=false
fi

notes="$RUNNER_TEMP/notes.md"
{
    if [[ -z "$published" ]]; then
        echo 'BP Align matches doubles, harmonies and backing vocals to a lead vocal in an ARA 2 host. It supports keyboard control, VoiceOver on Mac and NVDA speech and braille on Windows.'
    else
        echo '## Changes'
        echo
        if git merge-base --is-ancestor "$BEFORE" HEAD 2>/dev/null; then
            git log --first-parent --reverse --format='- %s' "$BEFORE..HEAD"
        else
            git log -1 --format='- %s'
        fi
    fi
    echo
    echo '## Installation'
    echo
    echo 'Choose the PKG for Apple silicon running macOS 13 or later, or the EXE for Windows 10 version 1803 or later on x64. Both installers are unsigned. The Mac plug-in is ad hoc signed and has not been notarized.'
    echo
    echo "[Setup, alignment and keyboard controls](https://github.com/$GITHUB_REPOSITORY/blob/$tag/README.md)"
} >"$notes"

# Only resume a draft created for the same commit.
if draft=$(gh release view "$tag" --json isDraft,targetCommitish --jq '[.isDraft,.targetCommitish] | @tsv'); then
    [[ "$draft" == $'true\t'"$GITHUB_SHA" ]] || { echo "Conflicting release for $tag" >&2; exit 1; }
else
    gh release create "$tag" --draft --target "$GITHUB_SHA" --title "BP Align $VERSION" --notes-file "$notes"
fi
gh release upload "$tag" "$mac" "$win" --clobber
gh release edit "$tag" --draft=false --latest="$latest"
