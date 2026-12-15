# t-texts: altos-texts.c built with -DSTORE='"st"' -DSMSCMD="\"$S/fakesms\"" -DTAPFILE='"tap"' -DJAIL='"./fakejail"' -DPHOTO_DIR='"."' -DCONTACTS_FILE='"ct"' -DPHONECMD="\"$S/fakephone\""; root/ui/altos-photo: os/photo/altos-photo.c
S=${S:?set S to a scratch folder holding root/ui/t-texts}; R=$S/root; cd $S; export LANG=C.UTF-8 HOME=/root; unset TMUX TMUX_PANE
I="tmux -L tin -f $S/in.conf"; O="tmux -L tout -f $S/out.conf"; $I kill-server 2>/dev/null; $O kill-server 2>/dev/null; sleep .3
printf 'set -g mouse on\nset -g status off\nset -g escape-time 10\nset -g default-terminal tmux-256color\nset -ga terminal-features ",tmux-256color:RGB"\n' > in.conf; printf 'set -g status off\nset -g escape-time 10\nset -ga terminal-features ",*:RGB"\n' > out.conf
rm -rf st sent failnext tap ct called altos-unread; mkdir -m700 st; printf '#!/bin/sh\necho "$1|$2" >> %s/called\n' "$S" > fakephone; chmod 755 fakephone; n=$(date +%s); hx(){ printf "$1" | od -An -tx1 | tr -d ' \n'; }
out(){ echo "out $1 $2 $(hx "$3")" >> st/messages; }
out $((n-90000)) +12505550123 'Are we still on for Saturday?'; out $((n-3000)) 2505550123 'Running ten minutes late, sorry about that. Save me a seat near the window if you can!'
out $((n-2000)) +16045550188 'caf\303\251 \360\237\230\200 \346\227\245\346\234\254 ok'
# a received text: "hellohello" from a sample number, today
echo "in $n 040b917238880900f10000622110909200000ae8329bfd4697d9ec37" >> st/messages
echo "in $n 040b915220555510f30000622110909200000ae8329bfd4697d9ec37" >> st/messages
echo 'in 5 00ff' >> st/messages
$O new-session -d -x 60 -y 36 "$I new-session -s m 'sleep 600'"; sleep .7
$I new-window -S -n texts "$S/root/ui/t-texts 2>$S/err; echo exit \$? >> $S/err; sleep 1"; sleep .8
P(){ $O capture-pane -p; }; shot(){ $O capture-pane -e -p | sed 's/$/\r/' | sed '$ s/\r$//' | head -c -1 | chroot $R /ui/render /ui/$1.png; }
tap(){ $O send-keys -l "$(printf '\033[<0;%d;%dM\033[<0;%d;%dm' $2 $1 $2 $1)"; sleep ${3:-.5}; }
ty(){ $O send-keys -l "$1"; sleep .3; }
f=0; has(){ if P | grep -qF -- "$2"; then echo "ok   $1"; else echo "FAIL $1"; f=1; P; fi; }; no(){ if P | grep -qF -- "$2"; then echo "FAIL $1"; f=1; else echo "ok   $1"; fi; }
ck(){ if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; f=1; fi; }
has "list" "Texts"; has "received thread" "+27838890001"; ck "numbers with and without +1 are one thread" '[ $(P | grep -c 2505550123) = 1 ]'; shot list
tap 6 20 .05; tap 2 4 .1; has "double tap does not go back" "Back"; sleep .5
has "newest thread opened" "hellohello"; shot thread
tap 2 4; tap 10 20; P | head -8 >/dev/null; tap 2 4; has "back to list" "Close"
row=$(P | grep -n 2505550123 | head -1 | cut -d: -f1); tap $row 20; has "bubble text" "Saturday"; shot long
ty 'hello there'; $O send-keys Enter; ty "line 2 with \$(id) 'quotes'"; ck "enter sends nothing" '[ ! -e sent ]'; has "two lines" "line 2"; shot compose
tap 34 55 .1; has "sending shown" "Sending to"; tap 34 55 .1; tap 34 55 1.6; ck "sent exactly once, text intact" '[ $(grep -c "send|" sent) = 1 ] && grep -qF "line 2 with \$(id) '"'quotes'"'" sent'; has "box cleared" "Text message"; shot sent
touch failnext; ty 'keep me'; tap 35 55 1.6; has "failure shown" "roaming"; has "draft kept" "keep me"; shot failed
tap 2 4; has "draft in list" "Draft: keep me"; rm failnext
tap 2 55; has "new screen" "Phone number"; tap 35 55; ck "no number, no send" '[ $(grep -c "send|" sent) = 2 ]'
ty '(604) 555-0199'; has "number kept as typed" "(604) 555-0199"; $O send-keys Enter; sleep .2; ty 'first text'; shot new; tap 35 55 1.7; ck "new text sent" 'grep -q "send|6045550199|first text" sent'; has "moved to its thread" "first text"; no "left new screen" "New text"
$O send-keys Escape; sleep .5; has "escape goes back" "Close"
ck "marked read" 'grep -q "7838890001" st/read && [ $(stat -c %a st/read) = 600 ]'
echo "in $n 040b917238880900f10000622110909201000ae8329bfd4697d9ec37" >> st/messages; sleep 1.5; P | sed -n 5,8p | grep -q 27838890001 && echo "ok   arrival moves thread to top by itself" || { echo FAIL arrival; f=1; }; shot unread
$O resize-window -x 60 -y 58; sleep .6; has "hidden keyboard size" "Texts"; $O resize-window -x 60 -y 10; sleep .5; has "tiny size survives" "Too small"; $O resize-window -x 60 -y 36; sleep .5; has "back to size" "Texts"
ck "second copy refused" '! $S/root/ui/t-texts </dev/null >/dev/null 2>&1'
# picture messages: a saved group message (as altos-mms writes it) and an announcement still waiting to download
mkdir -p -m700 st/mms/6b1-ab-0; printf 'dir in\nwho 2505550123, 6045550188\nfrom +16045550188\nto +17785550100\nto +12505550123\npart 1.jpg image/jpeg 3000\n' > st/mms/6b1-ab-0/meta; printf 'group hello' > st/mms/6b1-ab-0/text
echo "mms $n 6b1-ab-0" >> st/messages; sleep 1.5; has "group thread listed" "2505550123, 6045550188"
echo "in $n 400b912105550591f9000462213030731000540605040b8423f0010603beaf848c829854582d39008d92891a8018ea2b31323530353535303139392f545950453d504c4d4e008a808e02870788058103093a8083687474703a2f2f6d6d73632e746573742f7800" >> st/messages; sleep 1.5
has "waiting picture message shown in its own thread" "Picture message (34 KB)"; no "announcement is not garbage" "mmsc.test"; shot mms-list
row=$(P | grep -nF "2505550123, 6045550188" | head -1 | cut -d: -f1); tap $row 20; has "group bubble names the sender" "+16045550188:"; has "photo shown" "[Photo, 3 KB]"; no "group can be answered" "no number to reply"; shot mms-thread
ty 'hi all'; tap 34 55 1.7; ck "group reply goes to everyone" 'grep -qF "send|2505550123, 6045550188|hi all" sent'
# tapping a photo decodes it through the jail (here a stand-in that runs altos-photo directly) and leaves it for altos-term
python3 -c "import zlib,struct;c=lambda t,d:struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d));open('st/mms/6b1-ab-0/1.jpg','wb').write(b'\x89PNG\r\n\x1a\n'+c(b'IHDR',struct.pack('>IIBBBBB',40,30,8,2,0,0,0))+c(b'IDAT',zlib.compress(b''.join(b'\0'+b'\xff\x00\x00'*40 for _ in range(30))))+c(b'IEND',b''))"
printf '#!/bin/sh\n[ "$1" = 5003 ] && [ "$2" = /opt/altos-photo ] && [ "$3" = /altos-photo ] || exit 9\nexec %s/root/ui/altos-photo "$4" "$5"\n' "$S" > fakejail; chmod 755 fakejail
row=$(P | grep -n "Photo, 3 KB" | head -1 | cut -d: -f1); has "photo row offers a tap" "tap to view"; tap $row 8 1.5
ck "the photo is decoded and handed over" '[ "$(head -c 4 altos-photo 2>/dev/null)" = AP01 ] && [ $(stat -c %a altos-photo) = 600 ] && [ $(stat -c %s altos-photo) = $((12+40*30*4)) ]'
ck "no half-written file is left" '[ ! -e altos-photo.new ]'; mv altos-photo altos-photo.seen 2>/dev/null
printf 'junk' > st/mms/6b1-ab-0/1.jpg; tap $row 8 1.5; has "a broken photo says so" "Could not open this photo"; ck "and hands nothing over" '[ ! -e altos-photo ] && [ ! -e altos-photo.new ]'; tap 2 4
# contacts: from the shell, then on screen
T=$S/root/ui/t-texts; $T contacts add +12505550123 Alice Example; ck "contacts add from the shell" 'grep -qF "+12505550123	Alice Example" ct && [ $(stat -c %a ct) = 600 ]'
ck "a name of only invisible characters is refused" '! $T contacts add 6045550100 "$(printf "\342\200\256\007")" 2>/dev/null'; ck "a bad number is refused" '! $T contacts add 60x5550100 Bob 2>/dev/null'
sleep 1.2; has "names replace numbers in the list" "Alice Example, 6045550188"; no "the number is not shown for a contact" "2505550123"; shot names
tap 2 42; has "the Contacts screen" "Contacts"; has "the contact listed" "+12505550123"
tap 2 55; has "adding a contact" "New contact"; ty 'Bob  Builder'; $O send-keys Enter; sleep .2; ty '(604) 555-0177'; $O send-keys Enter; sleep .5
has "saved, shown with its number" "6045550177"; has "spaces folded in the name" "Bob Builder"; ck "in the file" 'grep -qF "6045550177	Bob Builder" ct'; shot person
tap 11 45 1; ck "Call dials through the phone service" 'grep -qF "dial|6045550177" called'; has "says it is calling" "Calling 6045550177"
tap 15 10; has "Edit opens the contact" "Edit contact"; tap 7 20; for i in 1 2 3 4 5 6 7; do $O send-keys BSpace; done; ty 'Robert'; tap 17 30 .6; ck "renamed, the number kept once" '[ $(grep -c 6045550177 ct) = 1 ] && grep -qF "6045550177	Bob Robert" ct'
tap 11 10; has "Text opens the conversation by name" "Bob Robert"; tap 2 4; has "Back goes to the contact" "Delete"; no "it is not armed yet" "Tap again to delete"
tap 15 45; has "Delete asks once more" "Tap again to delete"; tap 15 45 .6; ck "deleted" '! grep -q 6045550177 ct'; has "back on the list" "Alice Example"; no "gone from the list" "Bob Robert"
tap 2 4; tap 2 55; ty 'ali'; has "typing a name offers the contact" "Alice Example"; tap 11 20; has "picked: the number is filled in" "+12505550123"; ty 'from a contact'; tap 35 55 1.7
ck "sent to the contact's number" 'grep -qF "send|+12505550123|from a contact" sent'; has "the conversation is named" "Alice Example"
tap 2 55; has "Info opens the contact" "Edit"; tap 2 4; tap 2 4
# the unread summary for altos-term's alerts
rm -f altos-unread; $T --unread new; ck "summary written, root only" '[ $(stat -c %a altos-unread) = 600 ] && grep -qE "^U [0-9]+ [0-9]+ [0-9-]+ 1$" altos-unread'
ck "it holds no message text" '! grep -q hello altos-unread'; cat altos-unread
# junk input
i=0; while [ $i -lt 60 ]; do head -c 400 /dev/urandom | tr -d '\023\003\033' > junk; tmux -L tout load-buffer junk; $O paste-buffer -r; tap $((i%36+1)) $((i*7%47+13)) .02; i=$((i+1)); done; sleep 1
ck "survives junk" '! grep -q exit err'
for q in 1 2 3; do $O send-keys Escape; sleep .6; done; sleep 2; ck "clean exit 0" 'grep -q "exit 0" err'; cat err; ck "tap lock released" 'flock -n tap true'
$I kill-server; $O kill-server 2>/dev/null; echo failed=$f
