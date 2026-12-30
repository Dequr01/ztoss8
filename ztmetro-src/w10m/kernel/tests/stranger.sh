# On the device, as root: stranger.sh DIR WINROOT: runs C:\t\stranger.exe where another device can reach it. Two network
# namespaces of our own with a cable between them; the network of the device is not touched. The kernel runs as whoever
# owns DIR. First as always, then with POCKETNT_NET_OPEN=1, which shows that what is missing the first time was sent.
# At the end a network whose IPv6 leads nowhere.
cd "$1" || exit 1
root=$2 owner=$(stat -c %u "$1")
unshare -n sleep 90 & here=$!
unshare -n sleep 90 & there=$!
trap 'kill $here $there 2> /dev/null' EXIT
sleep 0.5
at_here() { nsenter -t $here -n -- "$@"; }
at_there() { nsenter -t $there -n -- "$@"; }
at_here ip link add cable0 type veth peer name cable1
at_here ip link set cable1 netns $there
at_here ip addr add 192.0.2.1/24 dev cable0
at_here ip addr add 2001:db8::1/64 dev cable0 nodad
at_there ip addr add 192.0.2.2/24 dev cable1
at_there ip addr add 2001:db8::2/64 dev cable1 nodad
at_here ip link set lo up; at_here ip link set cable0 up
at_there ip link set lo up; at_there ip link set cable1 up

connects() { at_there nc -z -w 2 "$@" < /dev/null > /dev/null 2>&1 && echo "the other device to $*: connected" || echo "the other device to $*: refused"; }
sends() { local what=$1; shift; echo "$what" | at_there nc -u -q 1 "$@" > /dev/null 2>&1; }

for open in 0 1; do
    echo "POCKETNT_NET_OPEN=$open"
    at_there nc -l -p 6000 true > /dev/null 2>&1 & answers=$!
    at_there nc -u -l -p 5000 echo answer > /dev/null 2>&1 & answers="$answers $!"
    rm -f k.log
    at_here su "$owner" env POCKETNT_NET_OPEN=$open timeout -s KILL 30 ./pocketnt --root "$root" --log k.log -v 'C:\t\stranger.exe' > stranger.out 2>&1 < /dev/null & program=$!
    sleep 4
    connects 192.0.2.1 4000
    connects 192.0.2.1 4001
    connects 2001:db8::1 4001
    sends uninvited 192.0.2.1 4002
    sends uninvited 192.0.2.1 4003
    sends uninvited6 2001:db8::1 4003
    sends uninvited 192.0.2.1 4004
    wait $program
    kill $answers 2> /dev/null
    cat stranger.out
done
echo "IPv6 without a way out"
at_here ip link add silent type dummy
at_here ip link set silent up
at_here ip -6 route add 2001:db8:dead::/48 dev silent src 2001:db8::1
at_there nc -l -p 6000 true > /dev/null 2>&1 & answers=$!
at_here su "$owner" timeout -s KILL 60 ./pocketnt --root "$root" --log k.log -v 'C:\t\stranger.exe' 6 2>&1 < /dev/null
kill $answers 2> /dev/null
rm -f stranger.out
