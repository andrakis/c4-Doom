#!/bin/bash
# termssh.sh -- `doom -term` in C4IX over ssh (plan-termgame T2), as test-ssh logs in
# (src/c4pc/test-ssh.sh: its host key and root's password laid over a link of the tree's
# disk, Dropbear in C4IX on c4pc-host at 200 MHz with the MMU, its card on a UDP cable to
# a QEMU hub with the user network's hostfwd), then termssh.py at each size: frames a
# second and bytes over 10 s of the title loop's demo, Up held, Ctrl-C, the terminal
# given back; and Doom's own log of the keys it was given (-termdebug).
#   TS_SIZES="80x25 160x50"  TS_MODES="x kitty"  TS_SECS=10  TS_ARGS="-termsize 200x60"   (from c4's root)
set -u
IMAGES=${IMAGES:-src/c4bb/images}
W=.c4pc/termssh
HERE=src/c4pc
fail=0
ok () { echo "  ok    $*"; }
bad () { echo "  FAIL  $*"; fail=1; }
for t in ssh ssh-keygen openssl python3 qemu-system-x86_64; do
  command -v $t > /dev/null || { echo "termssh: no $t (QEMU: . ~/opt/pctools/env.sh)"; exit 1; }
done
rm -rf $W; mkdir -p $W
ssh-keygen -q -t ed25519 -N '' -C c4ix-termssh -f $W/hostkey || bad "ssh-keygen"
python3 $HERE/ssh-hostkey.py $W/hostkey $W/c4ix-sshkey || bad "the key's conversion"
PW=$(head -c 12 /dev/urandom | base64 | tr -d '/+=' | cut -c1-12)
printf 'root:%s:::::::\n' "$(openssl passwd -5 "$PW")" > $W/c4ix-shadow
printf '#!/bin/sh\nprintf "%%s\\n" "$C4_PW"\n' > $W/askpass.sh
chmod +x $W/askpass.sh

# the tree's disk linked, the key and the shadow laid over it as copies (test-ssh's mkdrive)
d=$W/disk; a=$W/add
mkdir -p $d $a
cp -as "$(realpath $IMAGES/disk)/." $d/
cp $W/c4ix-sshkey $W/c4ix-shadow $a/
for f in $a/*; do rm -f $d/$(basename $f); cp $f $d/; done
rm -f $d/c4ix.sizes
python3 $HERE/pc/disksizes.py "$(realpath $IMAGES/disk)/c4ix.sizes" $a > $d/c4ix.sizes
rm -f $d/c4ix.vfs.txt
sed 's/^\(\t*\)shadow: c4ix-shadow\( mode(0600)\)\{0,1\}$/&\n\1dropbear\/:\n\1\tdropbear_ed25519_host_key: c4ix-sshkey/' \
  "$(realpath $IMAGES/disk)/c4ix.vfs.txt" > $d/c4ix.vfs.txt
grep -q 'dropbear_ed25519_host_key' $d/c4ix.vfs.txt || bad "the manifest has no host key"

udp=7470; tcp=7471
echo "  ---   C4IX on c4pc-host (32-bit, 200 MHz, MMU), ssh to 127.0.0.1:$tcp"
printf 'dropbear -F -E -p 22\necho sshd-ended\nexit\n' > $W/in.txt
echo "[127.0.0.1]:$tcp $(cut -d' ' -f1,2 $W/hostkey.pub)" > $W/known_hosts
qemu-system-x86_64 -M none -nodefaults -display none \
  -netdev user,id=u,net=10.4.0.0/24,host=10.4.0.254,dhcpstart=10.4.0.100,restrict=on,hostfwd=tcp:127.0.0.1:$tcp-10.4.0.2:22 \
  -netdev dgram,id=c,local.type=inet,local.host=127.0.0.1,local.port=$((udp + 1)),remote.type=inet,remote.host=127.0.0.1,remote.port=$udp \
  -netdev hubport,id=h0,hubid=0,netdev=u -netdev hubport,id=h1,hubid=0,netdev=c > $W/qemu.log 2>&1 &
qemu=$!
timeout -k 30 1800 ./c4pc-host -s --mmu -hz 200 -m 128 --net udp:$udp:$((udp + 1)) --net-id 1 -d $d $IMAGES/c4ix32.c4r \
  < $W/in.txt > $W/console.out 2> $W/console.err &
guest=$!
n=0
while [ $n -lt 300 ] && kill -0 $guest 2> /dev/null && ! grep -qa "Not backgrounding" $W/console.out; do sleep 1; n=$((n + 1)); done
grep -qa "Not backgrounding" $W/console.out && ok "dropbear listens ($n s after the boot began)" || { bad "dropbear never listened"; tail -5 $W/console.out; }
SSHO=(-F /dev/null -p $tcp -o StrictHostKeyChecking=yes -o UserKnownHostsFile=$W/known_hosts
      -o GlobalKnownHostsFile=/dev/null -o PreferredAuthentications=password,keyboard-interactive
      -o PubkeyAuthentication=no -o ConnectTimeout=120 -o LogLevel=ERROR -o NumberOfPasswordPrompts=1)
export SSH_ASKPASS=$PWD/$W/askpass.sh SSH_ASKPASS_REQUIRE=force C4_PW=$PW
unset SSH_AUTH_SOCK DISPLAY
for sz in ${TS_SIZES:-80x25 160x50}; do
  for mo in ${TS_MODES:-x kitty}; do
    if TERM=xterm-256color python3 games/doom/c4/termssh.py $sz ${TS_SECS:-10} $mo -- ssh "${SSHO[@]}" -tt root@127.0.0.1 \
         "/usr/games/bin/doom -term -termdebug /tmp/dbg-$sz-$mo.txt ${TS_ARGS:-}"; then ok "$sz $mo"; else bad "$sz $mo"; fi
    ssh "${SSHO[@]}" root@127.0.0.1 "cat /tmp/dbg-$sz-$mo.txt" < /dev/null > $W/dbg-$sz-$mo.txt 2> /dev/null
    ups=$(grep -c ' key 173 ' $W/dbg-$sz-$mo.txt)
    [ "$ups" -ge 2 ] && ok "$sz $mo: Doom was given Up down and up ($(grep ' key 173 ' $W/dbg-$sz-$mo.txt | awk '{print $NF}' | tr '\n' ' '))" \
      || bad "$sz $mo: Doom's key log: $(head -c 300 $W/dbg-$sz-$mo.txt | tr '\n' ' ')"
  done
done
kill $guest $qemu 2> /dev/null; wait 2> /dev/null
[ $fail = 0 ] && echo "termssh: OK" || { echo "termssh: FAILED"; tail -15 $W/console.out; }
exit $fail
