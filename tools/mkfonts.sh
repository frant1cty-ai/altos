#!/bin/sh
# mkfonts.sh [INTER_DIR] : make os/fonts/ (the Inter faces altos-term uses on the home and lock screens) from Inter 4.0 .otf files,
# cut down to Latin text so they stay small. Needs fonttools (pip install fonttools). On the phone they go to /usr/share/altos/fonts/.
# Inter is under the SIL Open Font License 1.1 (os/fonts/OFL.txt): https://github.com/rsms/inter
set -e; D=${1:-/usr/share/fonts/opentype/inter}
U="U+0020-007E,U+00A0-00FF,U+2010-2027,U+2030,U+2039-203A,U+20AC,U+2122,U+2190-2193,U+2212"
for f in InterDisplay-ExtraLight Inter-Light Inter-Regular Inter-Medium Inter-SemiBold; do
  pyftsubset "$D/$f.otf" --unicodes="$U" --layout-features='kern,tnum,case,ss01' --no-hinting --desubroutinize --output-file="os/fonts/$f.otf"
done
ls -l os/fonts
