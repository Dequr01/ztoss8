# Runs on the device. killer.sh OUTPUT SECONDS PROGRAM: what Android does to processes, at any moment: kills those that
# "ends keep" names in its OUTPUT, each a little after it came. Only processes of PROGRAM.
out=$1 end=$(( $(date +%s) + $2 )) program=$3 seen=0 killed=0
while [ $(date +%s) -lt $end ]; do
    for p in $(grep '^busy ' $out 2> /dev/null | tr -d '\r' | cut -d' ' -f2 | tail -n +$((seen + 1))); do
        seen=$((seen + 1))
        [ "$(readlink /proc/$p/exe)" = "$program" ] || continue
        usleep $((60000 + RANDOM * 5))
        kill -9 $p && killed=$((killed + 1))
    done
    usleep 2000
done
echo "killed $killed"
