#!/usr/bin/env bash
# Times osmium builds against each other on one PBF file.
#
#   benchmark/run.sh FILE.osm.pbf ROUNDS OUT_DIR NAME=OSMIUM [NAME=OSMIUM...]
#
# e.g. benchmark/run.sh france.osm.pbf 2 results stock=stock/osmium fork=fork/osmium
#
# Each OSMIUM must be a binary named osmium (it picks its command from its
# own name). In each round every build runs every command in turn, so drift
# on the machine hits them alike. Appends to OUT_DIR/times.csv (pbf,
# command, build, round, seconds, peak RSS in KB) and OUT_DIR/same.csv (pbf,
# command, whether every build's output is byte-identical to the first's).
# Needs GNU time (/usr/bin/time). benchmark/report.py makes a table of them.
set -euo pipefail
here=$(dirname "$(realpath "$0")")

# One command: run.sh --one COMMAND OSMIUM OUTPUT_FOLDER PBF. Export reads
# the admin extract its own build wrote.
if [[ $1 == --one ]]; then
  cmd=$2 osmium=$3 o=$4 pbf=$5
  case $cmd in
    fileinfo-e) exec "$osmium" fileinfo -e "$pbf" > "$o/fileinfo.txt" ;;
    # The chat-maps planet filter: boundaries, places, parks, ski areas,
    # campsites and universities.
    tags-filter-areas) exec "$osmium" tags-filter -O "$pbf" \
        nwr/boundary=administrative,national_park,protected_area,place nwr/place \
        wr/leisure=park,nature_reserve wr/landuse=winter_sports wr/tourism=camp_site wr/amenity=university \
        -o "$o/areas.osm.pbf" ;;
    # chat-maps/data-places' boundaries and places (tools/build-places-osm.mjs).
    tags-filter-admin) exec "$osmium" tags-filter -O "$pbf" nwr/boundary=administrative nwr/place -o "$o/admin.osm.pbf" ;;
    export-admin) exec "$osmium" export -O -c "$here/export-admin.json" --geometry-types=point,polygon -f geojsonseq \
        -x print_record_separator=false "$o/admin.osm.pbf" -o "$o/admin.geojsonseq" ;;
    *) echo "unknown command $cmd" >&2; exit 2 ;;
  esac
fi

commands=(fileinfo-e tags-filter-areas tags-filter-admin export-admin)
outputs=(fileinfo.txt areas.osm.pbf admin.osm.pbf admin.geojsonseq)

pbf=$(realpath "$1"); rounds=$2; out=$(realpath -m "$3"); shift 3
name=$(basename "$pbf" .osm.pbf)
mkdir -p "$out"
times=$out/times.csv; same=$out/same.csv
[[ -f $times ]] || echo "pbf,command,build,round,seconds,max_rss_kb" > "$times"
[[ -f $same ]] || echo "pbf,command,identical" > "$same"

echo "warming the page cache with $pbf ($(du -h "$pbf" | cut -f1))"
cat "$pbf" > /dev/null
for round in $(seq "$rounds"); do
  for build in "$@"; do
    b=${build%%=*}; osmium=$(realpath "${build#*=}")
    o=$out/$name/$b; mkdir -p "$o"
    for cmd in "${commands[@]}"; do
      /usr/bin/time -o "$o/time.txt" -f "%e,%M" "$0" --one "$cmd" "$osmium" "$o" "$pbf" > "$o/$cmd.log" 2>&1 \
        || { echo "$b $cmd failed:"; tail -5 "$o/$cmd.log"; exit 1; }
      t=$(tail -1 "$o/time.txt")
      echo "$name,$cmd,$b,$round,$t" >> "$times"
      echo "round $round: $b $cmd ${t%%,*} s"
    done
  done
done

# fileinfo -e's buffer counts and sizes are about how libosmium stores
# objects in memory, not the data: those lines are left out of its
# comparison.
first=${1%%=*}
for i in "${!commands[@]}"; do
  ok=yes
  for build in "$@"; do
    a=$out/$name/$first/${outputs[$i]} b=$out/$name/${build%%=*}/${outputs[$i]}
    if [[ ${commands[$i]} == fileinfo-e ]]; then
      cmp -s <(grep -v -i buffer "$a") <(grep -v -i buffer "$b") || ok=no
    else
      cmp -s "$a" "$b" || ok=no
    fi
  done
  echo "$name,${commands[$i]},$ok" >> "$same"
done
