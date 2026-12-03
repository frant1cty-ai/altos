#!/bin/sh
# spotify-login.sh : sign the phone's Spotify (ncspot) in from the PC. Needs Spotify Premium.
# On first start ncspot prints a sign-in link and waits for the browser to come back to http://127.0.0.1:PORT on the
# PHONE, which a browser on the PC cannot reach. This shows the link from the phone's Spotify window; after you sign in,
# paste the address the browser ends on (the page fails to load: expected) and it is handed to ncspot on the phone.
# ncspot asks twice on first start (playback, then your library): run this once for each. The code is used once and
# not saved here. Nothing is opened to the network: the phone only talks to itself on 127.0.0.1.
cd "$(dirname "$0")/.." || exit 1
U=$(sh tools/ssh.sh 'tmux capture-pane -p -J -t main:spotify -S -80 2>/dev/null' | tr -d '\r' | grep -o 'https://accounts\.spotify\.com/[^ ]*' | tail -n 1)
[ -n "$U" ] || { echo "No sign-in link on the phone. Open Spotify there (home screen, Spotify tile) and try again."; exit 1; }
printf 'Open this link on the PC and sign in to Spotify:\n\n%s\n\n' "$U"
printf 'Then paste the address your browser ended on (starts with http://127.0.0.1:):\n> '; read -r R
printf '%s\n' "$R" | grep -Eqx 'http://127\.0\.0\.1:[0-9]{1,5}/(login|ncspot_login)\?[A-Za-z0-9_.~=&%-]+' || { echo "That is not the 127.0.0.1 address. Nothing was sent."; exit 1; }
# the pattern above allows no quotes or spaces, so it is safe inside the single quotes below
C=$(sh tools/ssh.sh "curl -s -m 10 -o /dev/null -w '%{http_code}' '$R'") || true
[ "$C" = 200 ] && echo "Signed in. If ncspot shows a second link, run this again." || echo "The phone's Spotify did not take it (HTTP ${C:-none}). Open the tile again and retry."
