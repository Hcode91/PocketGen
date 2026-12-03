# PocketGen

An Android collection of wrestling games, from 1980s arcade and NES titles up to the 2K24 era, each
planned as a native port. PocketGen ships no game data: every game runs from files you provide from
your own copy.

## Status

Starter shell. The library lists 238 games, grouped by system, year or A–Z, with search and filters.
Each game has a page where you can link your own file (ROM or disc image) or folder (PC install) and
work out its SHA-1, which will later be matched against known-good versions. No port is playable yet.

## How games are labelled

| Port type | Meaning |
| --- | --- |
| Recomp port | Planned native recompiled port, built from the user's own files |
| Already on Android | Shipped on Android originally |
| Java/BREW runtime | Feature-phone game; needs a Java ME / BREW runtime |
| iOS runtime | iOS-only; needs an iOS userland runtime |
| Needs server | Online-only; needs a replacement server as well as the files |
| Past cutoff | Newer than the 2K24-era cutoff; kept on the list for now |

The catalogue lives in `app/src/main/assets/games.json`.

## Building

GitHub Actions builds a debug APK on every push to `main` (artifact `PocketGen-debug`).
Locally: `./gradlew assembleDebug`.

The debug build is signed with the fixed key in `keystore/` so new builds install over old ones.
It is a throwaway debug key, not a release key.

## Legal

PocketGen contains no copyrighted game code or assets. Game names are used only to identify the
games that the user's own files belong to; all trademarks belong to their owners.
