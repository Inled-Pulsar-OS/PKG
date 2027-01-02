#!/bin/bash
# Runs INSIDE the test VM at boot (as root). Prints PASS/FAIL lines; powers off at the end.
exec 2>&1
fails=0
ok()   { echo "PASS: $*"; }
bad()  { echo "FAIL: $*"; fails=$((fails+1)); }
chk()  { # chk "desc" actual expected
  if [ "$2" = "$3" ]; then ok "$1 = $3"; else bad "$1: got '$2' expected '$3'"; fi; }
expect=$(tr ' ' '\n' </proc/cmdline | sed -n 's/^pulsar.expect=//p')
echo "=== VM: $(uname -r) MemTotal=$(awk '/MemTotal/{print $2}' /proc/meminfo) kB cpus=$(nproc) expect=$expect"
# Expected values written independently of the generator
case $expect in
 tiny)   sw=130 vfs=100 dbg=67108864  db=268435456  wm=100 cp=0  pl=50% pd=10 sl=85% ml=268435456 ;;
 small)  sw=150 vfs=50  dbg=134217728 db=536870912  wm=125 cp=10 pl=55% pd=15 sl=90% ml=402653184 ;;
 medium) sw=170 vfs=50  dbg=268435456 db=1073741824 wm=150 cp=20 pl=60% pd=20 sl=90% ml=536870912 ;;
 large)  sw=180 vfs=50  dbg=268435456 db=1073741824 wm=150 cp=20 pl=60% pd=30 sl=90% ml=805306368 ;;
esac
chk "tier" "$(sed -n 's/^PROFILE=//p' /run/pulsaros/memprofile)" "$expect"
for k in swappiness:$sw vfs_cache_pressure:$vfs page-cluster:0 dirty_background_bytes:$dbg dirty_bytes:$db watermark_scale_factor:$wm compaction_proactiveness:$cp; do
  chk "vm.${k%%:*}" "$(cat /proc/sys/vm/${k%%:*})" "${k##*:}"; done
chk "sched_autogroup_enabled" "$(cat /proc/sys/kernel/sched_autogroup_enabled 2>/dev/null)" 1
chk "THP enabled" "$(sed 's/.*\[\(.*\)\].*/\1/' /sys/kernel/mm/transparent_hugepage/enabled)" madvise
# zram via zram-generator
chk "zram0 in /proc/swaps" "$(awk '$1=="/dev/zram0"{print $1}' /proc/swaps)" /dev/zram0
chk "zram0 priority" "$(awk '$1=="/dev/zram0"{print $5}' /proc/swaps)" 100
want=$(awk -v m="$(awk '/MemTotal/{print $2}' /proc/meminfo)" 'BEGIN{r=int(m/1024); if(r>16384)r=16384; print r}')
got=$(( $(cat /sys/block/zram0/disksize) / 1048576 ))
# zram-generator computes `ram` from MemTotal in MiB (rounded): allow +-1 MiB
[ $((got-want)) -le 1 ] && [ $((want-got)) -le 1 ] && ok "zram0 size ${got}MiB ~ min(ram,16384)=${want}" || bad "zram0 size ${got} vs ${want}"
chk "zram algorithm" "$(sed 's/.*\[\(.*\)\].*/\1/' /sys/block/zram0/comp_algorithm)" zstd
[ -e /sys/block/zram0 ] || { echo "--- zram diag"; systemctl status systemd-zram-setup@zram0 --no-pager 2>&1 | tail -8; ls -la /usr/lib/systemd/system-generators/ /usr/lib/systemd/zram-generator.conf; mkdir -p /tmp/g1; SYSTEMD_LOG_LEVEL=debug /usr/lib/systemd/system-generators/zram-generator /tmp/g1 /tmp/g1 /tmp/g1 2>&1 | tail -12; ls -R /tmp/g1; systemd-detect-virt; lsmod | grep zram; }
# oomd thresholds
systemctl is-active systemd-oomd >/dev/null && ok "systemd-oomd active" || bad "systemd-oomd not active"
f=$(systemd-analyze cat-config systemd/oomd.conf 2>/dev/null | grep -E '^(SwapUsedLimit|DefaultMemoryPressure)' | tr '\n' ' ')
echo "oomd effective config: $f"
echo "$f" | grep -q "DefaultMemoryPressureLimit=$pl" && ok "oomd pressure limit $pl" || bad "oomd pressure limit"
echo "$f" | grep -q "DefaultMemoryPressureDurationSec=${pd}s" && ok "oomd duration ${pd}s" || bad "oomd duration"
echo "$f" | grep -q "SwapUsedLimit=$sl" && ok "oomd swap $sl" || bad "oomd swap"
systemctl is-active power-profiles-daemon >/dev/null || systemctl start power-profiles-daemon 2>/dev/null
# user manager
uid=$(id -u testuser); systemctl start user@$uid.service; sleep 3
U() { timeout 60 runuser -u testuser -- env XDG_RUNTIME_DIR=/run/user/$uid DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/$uid/bus "$@"; }
chk "user@ controllers include io" "$(grep -c '\bio\b' /sys/fs/cgroup/user.slice/user-$uid.slice/user@$uid.service/cgroup.controllers)" 1
sp() { U systemctl --user show "$1" -p "$2" --value; }
chk "session.slice CPUWeight" "$(sp session.slice CPUWeight)" 200
chk "session.slice IOWeight" "$(sp session.slice IOWeight)" 200
chk "session.slice MemoryLow" "$(sp session.slice MemoryLow)" "$ml"
chk "session.slice ManagedOOMPreference" "$(sp session.slice ManagedOOMPreference)" avoid
chk "app.slice ManagedOOMMemoryPressure" "$(sp app.slice ManagedOOMMemoryPressure)" kill
chk "background.slice CPUWeight" "$(sp background.slice CPUWeight)" 50
if tr ' ' '\n' </proc/cmdline | grep -q '^pulsar.nostress$'; then echo "=== RESULT fails=$fails (no stress)"; [ $fails -eq 0 ] && echo '=== ALL PASS' || echo '=== SOME FAIL'; systemctl poweroff; exit 0; fi
# stress: fake shell in session.slice, memory hog in app.slice
U systemd-run --user --slice=session.slice --unit=fakeshell python3 -c "
b=bytearray(150<<20)
for i in range(0,len(b),4096): b[i]=1
import time
while True:
    for i in range(0,len(b),4096*64): b[i]=2
    time.sleep(1)"
echo "fakeshell: $(U systemctl --user is-active fakeshell.service) / $(U systemctl --user status fakeshell.service --no-pager 2>&1 | tail -4)"
total=$(awk '/MemTotal/{print int($2/1024)}' /proc/meminfo)
echo "=== hog: incompressible python hog, 150% of RAM (3:1 compressible), then random re-touching (${total}M), in app.slice"
nooomd=$(tr ' ' '\n' </proc/cmdline | grep -c '^pulsar.nooomd$')
[ "$nooomd" = 1 ] && { systemctl mask --now systemd-oomd.service systemd-oomd.socket; echo "CONTROL RUN: systemd-oomd masked and stopped"; }
U systemd-run --user --slice=app.slice --unit=hog -p RuntimeMaxSec=140 -p MemoryHigh=200M -p MemorySwapMax=0 python3 -c "
import os, time
target=800; chunks=[]
try:
    for i in range(target):
        chunks.append(bytearray(os.urandom(1<<18)+bytes(3<<18))); 
        time.sleep(0.002)
    import random
    n=len(chunks)
    while True:
        for _ in range(2000):
            c=chunks[random.randrange(n)]; c[random.randrange(0,1<<19,4096)]^=1
except MemoryError:
    time.sleep(999)"
echo '--- oomctl before hog'; oomctl 2>&1 | head -30
A=/sys/fs/cgroup/user.slice/user-$uid.slice/user@$uid.service/app.slice
for i in $(seq 1 75); do sleep 2; [ "$(U systemctl --user is-active hog.service)" != active ] && break
  [ $((i%8)) = 0 ] && echo "t=$((i*2))s app.slice memory.pressure: $(head -1 $A/memory.pressure) swap: $(awk '$1=="/dev/zram0"{print $4"/"$3}' /proc/swaps) avail: $(awk '/MemAvailable/{print int($2/1024)}' /proc/meminfo)M"; done
hogres=$(U systemctl --user show hog.service -p Result --value)
echo "hog state after ${i} polls: $(U systemctl --user is-active hog.service) Result=$hogres"
journalctl -u systemd-oomd --no-pager | tail -6 | cut -c1-260
echo "kernel OOM-killer events: $(journalctl --no-pager -k | grep -ci 'out of memory')"
echo "swap: $(awk 'NR>1{print $1,$4"/"$3}' /proc/swaps | tr '\n' ' ')"
if [ "$nooomd" = 1 ]; then
  journalctl -u systemd-oomd --no-pager | grep -q "Marked .*hog" && bad "control: oomd stopped but logged a kill" || ok "control: no oomd kill with oomd stopped (Result=$hogres)"
else
  journalctl -u systemd-oomd --no-pager | grep -q "Marked .*app.slice/hog.service for killing due to memory pressure" && ok "systemd-oomd killed hog.service (app.slice) for memory pressure" || bad "oomd did NOT kill hog.service (Result=$hogres)"
  journalctl -u systemd-oomd --no-pager | grep "Marked" | grep -qE "fakeshell|session.slice" && bad "oomd killed something in session.slice" || ok "oomd never killed anything in session.slice"
fi
chk "fakeshell (session.slice) still alive" "$(U systemctl --user is-active fakeshell.service)" active
echo "=== RESULT fails=$fails"
[ $fails -eq 0 ] && echo "=== ALL PASS" || echo "=== SOME FAIL"
systemctl poweroff
