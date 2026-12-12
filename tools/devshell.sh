# shellcheck shell=bash
# Sourced by install.sh, build.sh and run.sh: the flake's devshell (flake.nix,
# pinned by flake.lock: g++ and FoundationDB 8.0.1) as shell environment.
#
#   devshell_realise OUT_DIR   print-dev-env into OUT_DIR/devshell.sh, with
#                              OUT_DIR/devshell-profile as its GC root
#   devshell_load              source the devshell, realising it first if needed
#
# devshell_load takes, in order:
#   1. $GARRISON_DEVSHELL, if set (a file written by devshell_realise);
#   2. /opt/garrison/devshell.sh, which install.sh writes as root (CI, the box);
#   3. build/devshell/devshell.sh in this folder, realised here as the current
#      user and realised again when flake.nix or flake.lock is newer than it.
# Case 3 needs a Nix this user can build with (a desk with Nix); a clean box
# runs install.sh first.

DEVSHELL_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

devshell_nix() {
	local n
	for n in "$(command -v nix 2>/dev/null)" /nix/var/nix/profiles/default/bin/nix "$HOME/.nix-profile/bin/nix"; do
		[ -n "$n" ] && [ -x "$n" ] && { echo "$n"; return 0; }
	done
	return 1
}

devshell_realise() {
	local out="$1" nix
	nix="$(devshell_nix)" || { echo "devshell: Nix is not installed; run install.sh as root first" >&2; return 1; }
	mkdir -p "$out"
	# write to a temporary file first: a failed realise must not leave a
	# half-written devshell.sh that a later run would source
	"$nix" --extra-experimental-features 'nix-command flakes' print-dev-env \
		--profile "$out/devshell-profile" "path:$DEVSHELL_ROOT" >"$out/devshell.sh.tmp" || {
		rm -f "$out/devshell.sh.tmp"
		echo "devshell: nix print-dev-env failed" >&2
		return 1
	}
	mv "$out/devshell.sh.tmp" "$out/devshell.sh"
}

devshell_load() {
	local env="${GARRISON_DEVSHELL:-}"
	if [ -z "$env" ] && [ -f /opt/garrison/devshell.sh ]; then
		env=/opt/garrison/devshell.sh
	fi
	if [ -z "$env" ]; then
		local dir="$DEVSHELL_ROOT/build/devshell"
		env="$dir/devshell.sh"
		if [ ! -f "$env" ] || [ "$DEVSHELL_ROOT/flake.nix" -nt "$env" ] || [ "$DEVSHELL_ROOT/flake.lock" -nt "$env" ]; then
			echo "devshell: realising the flake's devshell into $dir" >&2
			devshell_realise "$dir" || return 1
		fi
	fi
	[ -f "$env" ] || { echo "devshell: $env is missing" >&2; return 1; }
	# print-dev-env's output reads unset variables: source it without set -u
	local had_u=0
	case $- in *u*) had_u=1 ;; esac
	set +u
	# shellcheck disable=SC1090
	source "$env"
	[ "$had_u" = 1 ] && set -u
	return 0
}
