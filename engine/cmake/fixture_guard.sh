#!/bin/sh
set -eu

fail() {
  echo "fixture guard: $*" >&2
  exit 1
}

action=${1:-}
root=${2:-}
build=${3:-}

case "$action" in
  create|validate|remove) ;;
  *) fail "unknown action: $action" ;;
esac
[ -n "$root" ] || fail "root is required"
[ -n "$build" ] || fail "build directory is required"

case "$(uname -s)" in
  Darwin)
    # Follow symlinked parent components to check the resolved owner and mode.
    stat_uid() { stat -L -f '%u' "$1"; }
    stat_perm() { stat -L -f '%Sp' "$1"; }
    ;;
  *)
    stat_uid() { stat -L -c '%u' "$1"; }
    stat_perm() { stat -L -c '%A' "$1"; }
    ;;
esac

check_parent() {
  parent=$1
  [ -d "$parent" ] || fail "parent is not a directory: $parent"
  owner=$(stat_uid "$parent") || fail "cannot stat parent: $parent"
  uid=$(id -u)
  if [ "$owner" != "$uid" ] && [ "$owner" != "0" ]; then
    fail "parent is owned by an untrusted principal: $parent"
  fi
  perm=$(stat_perm "$parent") || fail "cannot stat parent permissions: $parent"
  gw=$(printf '%s' "$perm" | cut -c6)
  ow=$(printf '%s' "$perm" | cut -c9)
  sticky=$(printf '%s' "$perm" | cut -c10)
  if [ "$gw" = "w" ] || [ "$ow" = "w" ]; then
    case "$sticky" in
      t|T) ;;
      *) fail "parent is writable by other principals without a sticky bit: $parent" ;;
    esac
  fi
}

validate_root() {
  [ ! -L "$root" ] || fail "root is a symbolic link: $root"
  [ -d "$root" ] || fail "root is not a directory: $root"
  owner=$(stat_uid "$root") || fail "cannot stat root: $root"
  [ "$owner" = "$(id -u)" ] || fail "root is not owned by the current user: $root"
  perm=$(stat_perm "$root") || fail "cannot stat root permissions: $root"
  perm10=$(printf '%s' "$perm" | cut -c1-10)
  [ "$perm10" = "drwx------" ] || fail "root permissions are not private: $root"
  marker="$root/.copperline-test-marker"
  [ ! -L "$marker" ] || fail "marker is a symbolic link: $marker"
  [ -f "$marker" ] || fail "test root marker is missing: $root"
  mowner=$(stat_uid "$marker") || fail "cannot stat marker: $marker"
  [ "$mowner" = "$(id -u)" ] || fail "marker is not owned by the current user: $marker"
  mperm=$(stat_perm "$marker") || fail "cannot stat marker permissions: $marker"
  mperm10=$(printf '%s' "$mperm" | cut -c1-10)
  mrest=$(printf '%s' "$mperm10" | cut -c5-10)
  [ "$mrest" = "------" ] || fail "marker permissions allow group or other access: $marker"
  marker_text=$(cat "$marker") || fail "cannot read marker: $marker"
  [ "$marker_text" = "$build" ] || fail "test root belongs to another build: $root"
}

create_root() {
  if [ -e "$root" ] || [ -L "$root" ]; then
    validate_root
    return
  fi
  parent=$(dirname "$root")
  check_parent "$parent"
  umask 077
  mkdir -m 700 "$root" || fail "cannot create private root: $root"
  marker="$root/.copperline-test-marker"
  printf '%s\n' "$build" > "$marker" || fail "cannot write marker: $marker"
  chmod 600 "$marker" || fail "cannot protect marker: $marker"
  validate_root
}

remove_root() {
  if [ ! -e "$root" ] && [ ! -L "$root" ]; then
    return
  fi
  validate_root
  rm -rf -- "$root"
}

case "$action" in
  create) create_root ;;
  validate) validate_root ;;
  remove) remove_root ;;
esac
