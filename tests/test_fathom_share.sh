#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Additional terms under GPLv3 section 7: see LICENSE.
#
# Off-device test of fathom-share (the network drive): "on" leaves one mdnsd
# and "off" none, also when an mdnsd is slow to go (ignores TERM), when
# lighttpd went first, and when an mdnsd from before is still about (two were
# found on the H2). Against a root made here, with stand-ins for lighttpd,
# mdnsd and pidof.
#   sh tests/test_fathom_share.sh    (under dash too, when there is one)
set -u
. "$(dirname "$0")/lib.sh"
S=$R/mnt/sd/fathom/share
RUN=$R/var/run/fathom-share
mkdir -p $T/bin $T/st $S/usr/sbin $S/usr/lib/lighttpd $R/mnt/sd/Music $R/mnt/sd/fathom/keys $RUN
echo crt > $R/mnt/sd/fathom/keys/drive.crt
echo key > $R/mnt/sd/fathom/keys/drive.key
rooted $SRC/usr/sbin/fathom-share $T/fathom-share

# lighttpd: daemonises as the real one does, its pid in the file its
# configuration names
cat > $S/usr/sbin/lighttpd <<X
#!/bin/sh
pf=\$(sed -n 's/^server.pid-file = "\\(.*\\)"/\\1/p' "\$2")
$SLEEP 300 > /dev/null 2>&1 &
echo \$! > "\$pf"
echo \$! >> $T/st/lighttpds
X
# mdnsd: runs until stopped; with st/stubborn it ignores TERM (only KILL ends it)
cat > $S/usr/sbin/mdnsd <<X
#!/bin/sh
[ -f $T/st/stubborn ] && trap '' TERM
while :; do $SLEEP 0.05; done
X
# pidof: the stand-ins of this test only, by their path
cat > $T/bin/pidof <<X
#!/bin/sh
p=\$(pgrep -f "^/bin/sh $S/usr/sbin/\$1( |\\\$)" | tr '\n' ' ')
[ -n "\$p" ] || exit 1
echo \$p
X
chmod +x $S/usr/sbin/lighttpd $S/usr/sbin/mdnsd $T/bin/pidof
PATH=$T/bin:$PATH

share() { echo secret | sh $T/fathom-share "$1" $R/mnt/sd/Music 2>> $T/st/err; }   # (the folder named: "${2:-/mnt/sd/Music}" is not rooted)
mdnsds() { set -- $(pidof mdnsd); echo $#; }
lighttpd_alive() { [ -f $RUN/lighttpd.pid ] && kill -0 "$(cat $RUN/lighttpd.pid)" 2>/dev/null; }

check "on: on" '[ "$(share on)" = on ]'
check "on: lighttpd and one mdnsd" 'lighttpd_alive && [ $(mdnsds) = 1 ]'
check "off: off" '[ "$(share off)" = off ]'
check "off: no mdnsd, no lighttpd" '[ $(mdnsds) = 0 ] && ! lighttpd_alive'

touch $T/st/stubborn
share on > /dev/null
check "an mdnsd that ignores TERM: started" '[ $(mdnsds) = 1 ]'
share off > /dev/null
check "an mdnsd that ignores TERM: gone after off" '[ $(mdnsds) = 0 ]'
rm $T/st/stubborn

share on > /dev/null
kill "$(cat $RUN/lighttpd.pid)"
until_ '! lighttpd_alive'
share on > /dev/null
check "lighttpd gone, on again: still one mdnsd" '[ $(mdnsds) = 1 ]'

# one from before whose pid file is gone (as after the H2's two)
rm -f $RUN/mdnsd.pid
kill "$(cat $RUN/lighttpd.pid)"
until_ '! lighttpd_alive'
share on > /dev/null
check "an mdnsd with no pid file, on again: one mdnsd" '[ $(mdnsds) = 1 ]'
share off > /dev/null
check "and off: none" '[ $(mdnsds) = 0 ]'

check "off when off: off" '[ "$(share off)" = off ]'
check "nothing said on stderr" '[ ! -s $T/st/err ]'

p=$(pidof mdnsd) && kill -9 $p
kill $(cat $T/st/lighttpds) 2>/dev/null
rm -rf "${T:?}"
finish
