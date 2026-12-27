#!/bin/bash
# copy_assets.sh <folder>: puts the menu files the game needs into <folder>/assets, which goes next to the program.
# The rest of assets/ belongs to The Missing Link.
set -e
dest=$(readlink -m "${1:?which folder?}")
cd "$(dirname "$(readlink -f "$0")")/../assets"
to="$dest/assets"
mkdir -p "$to"
cp --parents -r dialog.rml toast.rml rml.rcss ask.rcss \
    ChiaroNormal.otf ChiaroBold.otf LatoLatin-Regular.ttf LatoLatin-Bold.ttf Hylian64.ttf promptfont mplus \
    pause/{theme.rcss,slab.png,prompt.png} overlay "$to"
