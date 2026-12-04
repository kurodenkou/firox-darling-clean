# Run by Homebrew's arm64 bash under boxarm; output compared with
# bash_smoke.expected.
set -e
trap 'echo "exit trap"' EXIT
echo "bash ${BASH_VERSINFO[0]}.${BASH_VERSINFO[1]} on $OSTYPE"
for i in 1 2 3; do printf '%d^2=%d ' $i $((i * i)); done; echo
arr=(zero one two); declare -A map=([k]=v)
echo "${#arr[@]} ${arr[2]} ${map[k]}"
s="Hello, World"; echo "${s,,} ${s^^} ${s//o/0} ${s:7}"
f() { local x=$1; echo "f($x) -> $((x * 2))"; }; f 21
[[ abc =~ ^a(b)c$ ]] && echo "regex ${BASH_REMATCH[1]}"
shopt -s extglob; [[ file.tar.gz == *.@(gz|bz2) ]] && echo extglob
printf 'b\na\nc\n' | sort | tr '\n' ' '; echo
echo "$(echo nested $(echo subst))"
read -r a b <<< "here string"; echo "$a|$b"
diff <(printf 'x\n') <(printf 'x\n') && echo procsub
trap 'echo "caught USR1"' USR1; kill -USR1 $$
sleep 5 & pid=$!; kill $pid; wait $pid || echo "killed: $?"
(exit 7) || echo "subshell: $?"
"$BASH" -c 'echo "child bash $$ != parent"' | sed 's/[0-9]\+/N/'
x=0; for ((i = 0; i < 1000; i++)); do x=$((x + i)); done; echo "sum $x"
