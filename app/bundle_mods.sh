#!/usr/bin/env bash
# Packs the collab mods the app ships with into its assets (app/android/app/src/main/assets/bundled/).
# The mod files themselves are not in the repository: point MODS at a BepInEx/mods folder that has them.
# On first launch (and whenever list.txt changes) the app unpacks each <collab>.tar into
# XDiVEModLoader/cache/bundled/<collab>/, where the scanner lists them as "Bundled Mods".
#   bash app/bundle_mods.sh                 (default MODS: Restoration Mods testing/Collabs Resorted/BepInEx/mods)
set -e
H="$(cd "$(dirname "$0")" && pwd)"; R="$H/.."
MODS="${MODS:-$R/Restoration Mods testing/Collabs Resorted/BepInEx/mods}"
OUT="$H/android/app/src/main/assets/bundled"; T="$(mktemp -d)"
rm -rf "$OUT"; mkdir -p "$OUT"
# collab id | shown name | its code is ported into the mod library | mod folders
add() { local id="$1" name="$2" ported="$3"; shift 3
  mkdir -p "$T/$id"; printf '{"name":"%s","ported":%s}\n' "$name" "$ported" > "$T/$id/collab.json"
  for m in "$@"; do [ -d "$MODS/$m" ] || { echo "missing: $MODS/$m"; exit 1; }; cp -r "$MODS/$m" "$T/$id/"; done
  (cd "$T" && tar --format=ustar -cf "$OUT/$id.tar" "$id")
  echo "$id $(md5sum "$OUT/$id.tar" | cut -c1-32)" >> "$OUT/list.txt"; echo "bundled $name: $(du -h "$OUT/$id.tar" | cut -f1)"; }
add mhr "Monster Hunter collab" true MonHunCollabRestored MHR_Cards MHR_Crimson_Valstrax_Zero MHR_Gore_iCO MHR_Hunter_R MHR_Hunter_V \
    MHR_Rathalos_Armor_X MHR_Shagure_Armor_X MHR_Sinister_Gatling_Gun MHR_Sinister_Saber MHR_Zinogre_Iris
rm -rf "$T"
