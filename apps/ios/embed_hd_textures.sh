#!/bin/sh
# Copies the HD textures (tools/tvos/port makes them with frontline_upscale) into the app as
# HdTextures/, where the app finds them (Game.swift). Runs as a build step of the app, before
# Xcode signs it; only changed files are copied again. Without a folder the app has none, and
# those of an earlier build go. (Not "Textures": where case doesn't count, that's the folder of
# PNG replacements the game looks for, platform/src/render/replace.mm.)
#   embed_hd_textures.sh [folder with textures.pack and textures.idx]
set -e
to="${TARGET_BUILD_DIR:?run this from Xcode}/${CONTENTS_FOLDER_PATH:?}/HdTextures"
if [ -z "$1" ]; then
    rm -rf "$to"
    exit 0
fi
mkdir -p "$to"
rsync -a "$1/textures.pack" "$1/textures.idx" "$1/textures.total" "$to/"
