#!/bin/bash
# Static checks in a clean container (no kernel settings touched):
#  1. generator output for each tier at the boundaries (fake meminfo as INPUT only)
#  2. PROFILE override, garbage input, exit code always 0
#  3. systemd-analyze verify of units/slices/drop-ins, tmpfiles and sysctl syntax
PKG="$(cd "$(dirname "$0")/.." && pwd)"
docker run --rm --cap-add SYS_RESOURCE -v "$PKG/pulsaros-essential":/src:ro archlinux:latest bash -c '
cp -a /src/usr/lib/systemd/. /usr/lib/systemd/; cp -a /src/usr/lib/sysctl.d/. /usr/lib/sysctl.d/; cp -a /src/usr/lib/tmpfiles.d/. /usr/lib/tmpfiles.d/
install -m755 /src/usr/bin/pulsaros-optimizer /usr/bin/; cp /src/etc/systemd/system/pulsaros-optimizer.service /etc/systemd/system/
G=/usr/lib/systemd/system-generators/pulsaros-memprofile-generator; fails=0
t() { # kb expected_tier [conf]
  d=$(mktemp -d); printf "MemTotal:  %s kB\n" "$1" > $d/mi
  [ -n "$3" ] && echo "$3" > $d/conf
  PULSAR_MEMINFO=$d/mi PULSAR_PROFILE_CONF=$d/conf PULSAR_RUN_ROOT=$d/run sh $G /tmp/n /tmp/e /tmp/l; rc=$?
  got=$(sed -n "s/^PROFILE=//p" $d/run/pulsaros/memprofile 2>/dev/null)
  if [ "$rc" = 0 ] && [ "$got" = "$2" ]; then echo "PASS: $1 kB -> $got"; else echo "FAIL: $1 kB -> $got (want $2, rc=$rc)"; fails=$((fails+1)); fi; }
t 1048576 tiny; t 3800000 tiny; t 5242879 tiny; t 5242880 small; t 7900000 small; t 10485759 small; t 10485760 medium
t 16000000 medium; t 20971519 medium; t 20971520 large; t 33000000 large
t 3800000 large "PROFILE=large"; t 33000000 tiny "  PROFILE=tiny # x"; t 8000000 small "PROFILE=bogus"
d=$(mktemp -d); echo "MemTotal: abc kB" > $d/mi; PULSAR_MEMINFO=$d/mi PULSAR_RUN_ROOT=$d/run sh $G; [ $? = 0 ] && [ ! -e $d/run/pulsaros ] && echo "PASS: garbage meminfo -> exit 0, nothing written" || { echo "FAIL garbage"; fails=$((fails+1)); }
PULSAR_MEMINFO=/nonexistent sh $G; [ $? = 0 ] && echo "PASS: missing meminfo -> exit 0" || { echo "FAIL missing"; fails=$((fails+1)); }
echo "--- systemd-analyze verify"
for u in /etc/systemd/system/pulsaros-optimizer.service; do systemd-analyze verify --man=no $u && echo "PASS: verify $u" || { echo "FAIL verify $u"; fails=$((fails+1)); }; done
# (user-slice drop-ins are checked by their EFFECTIVE properties in the VM test, not here)
vfy() { out=$(systemd-analyze verify --man=no "$1" 2>&1); echo "$out" | grep -qiE "unknown|invalid|error|bad|failed" && echo "$out" || true; }
# efficacy check: a deliberately broken drop-in MUST be flagged
rm -rf /tmp/v && mkdir -p /tmp/v/bad.service.d && printf "[Service]\nExecStart=/bin/true\n" > /tmp/v/bad.service && printf "[Service]\nDelegat=io\n" > /tmp/v/bad.service.d/x.conf
[ -n "$(vfy /tmp/v/bad.service)" ] && echo "PASS: verify detects a broken drop-in (efficacy)" || { echo "FAIL: verify is blind to broken drop-ins"; fails=$((fails+1)); }
rm -rf /tmp/v && mkdir -p /tmp/v/x.service.d && printf "[Service]\nExecStart=/bin/true\n" > /tmp/v/x.service && cp /usr/lib/systemd/system/user@.service.d/50-pulsaros-delegate.conf /tmp/v/x.service.d/
out=$(vfy /tmp/v/x.service); [ -z "$out" ] && echo "PASS: verify user@ delegate drop-in" || { echo "FAIL verify delegate drop-in: $out"; fails=$((fails+1)); }
out=$(systemd-analyze cat-config systemd/oomd.conf 2>&1 | grep -c "^SwapUsedLimit"); [ "$out" = 1 ] && echo "PASS: oomd.conf.d picked up" || { echo "FAIL oomd conf"; fails=$((fails+1)); }
systemd-tmpfiles --cat-config 2>&1 | grep -q "transparent_hugepage" && echo "PASS: tmpfiles THP line parsed" || { echo "FAIL tmpfiles"; fails=$((fails+1)); }
for f in /usr/lib/sysctl.d/60-pulsaros-memory.conf; do grep -vE "^(#|-|$)" $f | grep -vqE "^[a-z_.-]+ = [0-9]+$" && { echo "FAIL sysctl syntax"; fails=$((fails+1)); } || echo "PASS: sysctl syntax $f"; done
python3 -V >/dev/null 2>&1 || pacman -Sy --noconfirm python >/dev/null 2>&1; python3 -m py_compile /usr/bin/pulsaros-optimizer && echo "PASS: optimizer compiles" || { echo "FAIL optimizer py"; fails=$((fails+1)); }
# optimizer: protect_desktop_from_oom lowers gnome-shell oom_score_adj, leaves others alone
cp /usr/bin/sleep /tmp/gnome-shell; cp /usr/bin/sleep /tmp/otherapp
/tmp/gnome-shell 300 & P1=$!; /tmp/otherapp 300 & P2=$!; echo 200 > /proc/$P1/oom_score_adj; echo 200 > /proc/$P2/oom_score_adj
python3 -c "
import importlib.machinery as m, importlib.util as u
l=m.SourceFileLoader(\"opt\",\"/usr/bin/pulsaros-optimizer\"); sp=u.spec_from_loader(\"opt\",l); mod=u.module_from_spec(sp); l.exec_module(mod); mod.protect_desktop_from_oom()"
a=$(cat /proc/$P1/oom_score_adj); b=$(cat /proc/$P2/oom_score_adj)
[ "$a" = -500 ] && [ "$b" = 200 ] && echo "PASS: optimizer protects gnome-shell (200 -> $a), leaves other apps ($b)" || { echo "FAIL optimizer oom protect: shell=$a other=$b"; fails=$((fails+1)); }
echo "=== STATIC fails=$fails"; exit $fails'
