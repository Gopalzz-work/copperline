D=/path/to/work
O=$1;shift
${BIN:-$D/b/copperline} check package $O --profile ${PROF:-/home/user/copperline/profiles/fab-jlcpcb.json} "$@" > $O.json; echo "exit $?"; python3 -I $D/review16/sum.py $O.json
