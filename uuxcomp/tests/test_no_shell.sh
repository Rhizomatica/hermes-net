#!/bin/bash
#
# uuxcomp/crmail regression test: envelope addresses must never be parsed by a
# shell.  RFC 5321 allows a quoted local part such as "`cmd`"@example.org, and
# Postfix hands it to uuxcomp unchanged.
#
# Puts stub uux, nncp-exec and rmail first in PATH; they record the arguments
# they get.  The test fails if a marker file appears (the shell ran the
# address) or if an address does not reach the transport as one argument.
#
set -u

here="$(cd "$(dirname "$0")" && pwd)"
root="$(dirname "$here")"

make -C "$root" uuxcomp crmail >/dev/null || { echo "build failed"; exit 1; }

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir "$work/bin"

for prog in uux nncp-exec rmail; do
    cat > "$work/bin/$prog" <<EOF
#!/bin/sh
{ echo "$prog:"; for a in "\$@"; do printf '  [%s]\n' "\$a"; done; } >> "$work/calls.log"
cat > /dev/null
EOF
done
printf '#!/bin/sh\n' > "$work/bin/mail_size_enforcement.sh"
chmod +x "$work/bin/"*

msg=$'From: a@b\nTo: c@d\nSubject: test\n\nbody\n'
# No whitespace in them (uuxcomp refuses that, see below): ${IFS} is the
# space a shell would put there.
sender='"`touch${IFS}'"$work"'/marker_sender`"@example.org'
rcpt='("$(touch${IFS}'"$work"'/marker_rcpt)'"'"'"@st)'

fail=0
bad() { printf '  FAIL: %s\n' "$*"; fail=1; }

run() { PATH="$work/bin:$PATH" "$@" 2>/dev/null; }

echo "== uuxcomp (uux) =="
echo "$msg" | run "$root/uuxcomp" -r -n -z "-a$sender" - 'st!crmail' "$rcpt"
echo "== uuxcomp (nncp) =="
echo "$msg" | run "$root/uuxcomp" -T nncp -r -n -z "-a$sender" - 'st!crmail' "$rcpt"
echo "== crmail =="
echo "$msg" | run "$root/crmail" '"`touch' "$work/marker_crmail\`\"@st" -oi

# uux joins its arguments with spaces and splits them again: a space in a
# quoted local part would make "gw!/etc/passwd" a file uux sends along.
# uuxcomp must refuse the address (EX_DATAERR, 65: Postfix bounces it).
spaced='("x gw!/etc/passwd y"@st)'
echo "== uuxcomp (address with a space) =="
for t in uucp nncp; do
    echo "$msg" | run "$root/uuxcomp" -T $t -r -n -z "-asender@example.org" - 'st!crmail' "$spaced"
    rc=$?
    [ $rc -eq 65 ] || bad "uuxcomp -T $t passed an address with a space (exit $rc)"
done
echo "$msg" | run "$root/uuxcomp" -r -n -z '-a"a b"@example.org' - 'st!crmail' '(rcpt@st)'
rc=$?
[ $rc -eq 65 ] || bad "uuxcomp passed a sender with a space (exit $rc)"

# uuxcomp (uux) and crmail daemonize: give them a moment to finish
for _ in $(seq 50); do
    [ "$(grep -c ':$' "$work/calls.log" 2>/dev/null)" -ge 3 ] && break
    sleep 0.1
done

for m in sender rcpt crmail; do
    [ -e "$work/marker_$m" ] && bad "shell ran the $m address"
done

grep -qF "[-a$sender]" "$work/calls.log" || bad "uux did not get the sender as one argument"
grep -qF "[$rcpt]" "$work/calls.log" || bad "uux did not get the recipient as one argument"
grep -qF '[-oi]' "$work/calls.log" && bad "crmail passed an option on to rmail"
grep -qF 'gw!/etc/passwd' "$work/calls.log" && bad "a transport got the address with a space"

if [ $fail -eq 0 ]; then
    echo "ALL TESTS PASSED"
else
    cat "$work/calls.log"
fi
exit $fail
