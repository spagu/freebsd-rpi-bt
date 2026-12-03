#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 The freebsd-rpi-bt authors
#
# tools/fetch-firmware.sh against a temporary copy of the tree, with stub
# fetch/curl/sha256 commands: no network, firmware/ of the repository is
# never touched.
#   sh tests/sh/test_fetch.sh

NAME=fetch-firmware
. "$(dirname "$0")/lib.sh"
mktmp
TREE=$WORK/tree
SERVE=$WORK/serve
LOG=$WORK/fetch.log
BIN=$WORK/bin
CORE="sh dirname basename awk sed mkdir rm mv cp chmod cut tr cat ls"
GOOD=broadcom/BCM4345C0.hcd

mkdir -p "$SERVE"
cp -R "$REPO/firmware/broadcom" "$SERVE/broadcom"

# newTree: fresh copy of tools/ and firmware/, fresh stubs, empty log.
newTree() {
	rm -rf "$TREE" "$BIN" "$WORK/fetchfail" "$WORK/serve.bad"
	mkdir -p "$TREE/tools"
	cp "$REPO/tools/fetch-firmware.sh" "$REPO/tools/firmware.list" "$TREE/tools/"
	cp -R "$REPO/firmware" "$TREE/firmware"
	toolbox "$BIN" $CORE sha256sum
	: > "$LOG"
	cat > "$BIN/fetch" <<STUB
#!/bin/sh
# stub fetch -q -o OUT URL: serve from \$SERVE
echo "\$4" >> "$LOG"
[ ! -e "$WORK/fetchfail" ] || exit 1
rel=\${4#*/debian/firmware/}
if [ -e "$WORK/serve.bad" ]; then echo garbage > "\$3"; exit 0; fi
cp "$SERVE/\$rel" "\$3"
STUB
	chmod +x "$BIN/fetch"
}

# run args...: run the script in the copy; sets rc, OUT, ERR.
run() {
	OUT=$WORK/out ERR=$WORK/err
	PATH=$BIN /bin/sh "$TREE/tools/fetch-firmware.sh" "$@" >"$OUT" 2>"$ERR"
	rc=$?
}

sumOf() { sha256sum "$1" | cut -d' ' -f1; }
GOODSUM=$(sumOf "$REPO/firmware/$GOOD")

newTree
run
expectStatus "all local files" 0 "$rc"
expectEq "no download for verified local files" "" "$(cat "$LOG")"
expectEq "three files reported from firmware/" 3 "$(grep -c '(firmware/)' "$OUT")"

newTree
rm "$TREE/firmware/$GOOD"
run
expectStatus "missing file is downloaded" 0 "$rc"
expectIn "url names the pinned commit and path" "$LOG" \
    "RPi-Distro/bluez-firmware/924fde7d1f0613d796e4512ac44ac33e4b91c4e3/debian/firmware/$GOOD"
expectEq "only the missing file is fetched" 1 "$(wc -l < "$LOG" | tr -d ' ')"
expectEq "downloaded file verifies" "$GOODSUM" "$(sumOf "$TREE/firmware/$GOOD")"
expectEq "no .part left" "" "$(ls "$TREE/firmware/broadcom" | grep '\.part$')"

newTree
echo corrupt >> "$TREE/firmware/$GOOD"
run
expectStatus "corrupt copy replaced by verified download" 0 "$rc"
expectEq "replacement verifies" "$GOODSUM" "$(sumOf "$TREE/firmware/$GOOD")"
expectEq "one download" 1 "$(wc -l < "$LOG" | tr -d ' ')"

newTree
echo corrupt >> "$TREE/firmware/$GOOD"
: > "$WORK/fetchfail"
run
expectStatus "corrupt copy and failing download" 1 "$rc"
expectIn "download failure named" "$ERR" "download failed: $GOOD"
expectEq "no .part left after failure" "" "$(ls "$TREE/firmware/broadcom" | grep '\.part$')"

newTree
rm "$TREE/firmware/$GOOD"
: > "$WORK/serve.bad"
run
expectStatus "bad checksum from the network" 1 "$rc"
expectIn "mismatch reported" "$ERR" "checksum mismatch, file not used: $GOOD"
[ ! -e "$TREE/firmware/$GOOD" ] && check ok "bad download not installed" ||
    check fail "bad download not installed"
expectEq "no .part left after mismatch" "" "$(ls "$TREE/firmware/broadcom" | grep '\.part$')"

newTree
D=$WORK/dest
run -i -d "$D"
expectStatus "install" 0 "$rc"
expectEq "flat names plus licence" "BCM43430A1.hcd BCM43430B0.hcd BCM4345C0.hcd LICENCE.cypress" \
    "$(ls "$D" | tr '\n' ' ' | sed 's/ $//')"
expectEq "installed file identical" "$GOODSUM" "$(sumOf "$D/BCM4345C0.hcd")"
expectEq "installed read-only" "-r--r--r--" "$(ls -l "$D/BCM4345C0.hcd" | cut -c1-10)"

newTree
rm "$TREE/firmware/$GOOD"
: > "$WORK/serve.bad"
run -i -d "$D.none"
expectStatus "install with bad download" 1 "$rc"
[ ! -e "$D.none" ] && check ok "destination not created on failure" ||
    check fail "destination not created on failure"

newTree
rm "$TREE/tools/firmware.list"
run
expectStatus "missing list file" 1 "$rc"
expectIn "list named" "$ERR" "cannot read"

newTree
grep -v '^commit' "$REPO/tools/firmware.list" > "$TREE/tools/firmware.list"
run
expectStatus "no commit line" 1 "$rc"
expectIn "commit line named" "$ERR" "no commit line"

newTree
grep '^commit' "$REPO/tools/firmware.list" > "$TREE/tools/firmware.list"
run
expectStatus "no file entries" 1 "$rc"
expectIn "entries named" "$ERR" "no files in"

newTree
run -x
expectStatus "unknown option" 2 "$rc"
expectIn "usage printed" "$ERR" "fetch-firmware.sh"
run extra
expectStatus "stray argument" 2 "$rc"

# curl is used when there is no fetch.
newTree
rm "$BIN/fetch"
rm "$TREE/firmware/$GOOD"
cat > "$BIN/curl" <<STUB
#!/bin/sh
# stub curl -fsSL -o OUT URL
echo "\$4" >> "$LOG"
cp "$SERVE/\${4#*/debian/firmware/}" "\$3"
STUB
chmod +x "$BIN/curl"
run
expectStatus "curl fallback" 0 "$rc"
expectIn "curl got the url" "$LOG" "debian/firmware/$GOOD"

newTree
rm "$BIN/fetch"
rm "$TREE/firmware/$GOOD"
run
expectStatus "neither fetch nor curl" 1 "$rc"
expectIn "reported" "$ERR" "neither fetch nor curl found"

# BSD sha256(1) is preferred when present.
newTree
cat > "$BIN/sha256" <<STUB
#!/bin/sh
echo sha256 >> "$WORK/sha.log"
sha256sum "\$2" | cut -d' ' -f1
STUB
chmod +x "$BIN/sha256"
: > "$WORK/sha.log"
run
expectStatus "sha256(1) used" 0 "$rc"
expectIn "sha256 stub was called" "$WORK/sha.log" sha256

newTree
rm "$BIN/sha256sum"
run
expectStatus "no checksum tool" 1 "$rc"
expectIn "reported" "$ERR" "neither sha256 nor sha256sum found"

# The repository's firmware/ is untouched by all of this.
expectEq "repository firmware verified still" "$GOODSUM" "$(sumOf "$REPO/firmware/$GOOD")"
[ -z "$(ls "$REPO/firmware/broadcom" | grep '\.part$')" ] && check ok "no .part in repository" ||
    check fail "no .part in repository"
finish
