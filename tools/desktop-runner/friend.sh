#!/bin/bash
# A friend for trying online play: desktop_runner, in a room of the room server.
#
#   friend.sh <server> <code> <core.so> <game> [frames] [out.ppm]    joins a TV that shows this code
#   friend.sh <server> host   <core.so> <game> [frames] [out.ppm]    makes a code to type at a TV
#
# DESKTOP_RUNNER: where the program is, if not next to this script. Needs curl.
set -euo pipefail

server=$1 code=$2 core=$3 game=$4
shift 4
runner=${DESKTOP_RUNNER:-$(dirname "$0")/desktop_runner}
folder=$(mktemp -d)
trap 'rm -rf "$folder"; kill $(jobs -p) 2>/dev/null || true' EXIT

ask() {  # method, path, [body]
    curl -sS --fail-with-body -X "$1" "$server/rooms$2" -H "Authorization: Bearer ${token:-}" \
        -H "Content-Type: application/json" ${3:+--data-binary "$3"}
}
# One text out of a JSON answer. Turns \r\n inside it into real line ends.
text() { grep -o "\"$1\":\"[^\"]*\"" <<<"$2" | head -1 | sed -e "s/^\"$1\":\"//" -e 's/"$//' -e 's/\\r/\r/g' -e 's/\\n/\n/g'; }
as_json() { sed -e ':a' -e 'N;$!ba' -e 's/\r/\\r/g' -e 's/\n/\\n/g' "$1"; }
wait_for() { until [ -s "$1" ]; do sleep 0.1; done; }
describe() { ask PUT "/$code/description" "{\"description\":\"$(as_json "$1")\"}" >/dev/null; }

if [ "$code" = host ]; then
    crc=$("$runner" "$core" "$game" 0 /dev/null | grep -o 'game [0-9a-f]\{8\}' | cut -d' ' -f2)
    room=$(ask POST "" "{\"game\":{\"crc\":\"$crc\",\"console\":\"nes\",\"title\":\"$(basename "$game" | sed 's/\.[^.]*$//')\"}}")
    code=$(text code "$room") token=$(text token "$room")
    way=(--invite "$folder")
    (
        wait_for "$folder/host.txt"
        describe "$folder/host.txt"
        echo "Type this code at the TV: $code"
        until friend=$(text description "$(ask GET "/$code/friend")") && [ -n "$friend" ]; do sleep 1; done
        printf '%s' "$friend" >"$folder/guest.part"
        mv "$folder/guest.part" "$folder/guest.txt"
    ) &
else
    room=$(ask POST "/$code/join" "{}")
    token=$(text token "$room")
    text description "$room" >"$folder/host.txt"
    way=(--accept "$folder")
    (
        wait_for "$folder/guest.txt"
        describe "$folder/guest.txt"
    ) &
fi

stun=$(grep -o '"stun":{[^}]*}' <<<"$room")
"$runner" "$core" "$game" "$@" "${way[@]}" --key "$(text key "$room")" \
    --stun "$(text host "$stun")" "$(grep -o '"port":[0-9]*' <<<"$stun" | cut -d: -f2)"
