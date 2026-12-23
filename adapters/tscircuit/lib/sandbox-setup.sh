#!/bin/bash
# Build the private file system of the sandbox and start Node without
# privileges. lib/sandbox.mjs starts this file inside new user, mount, network,
# PID, IPC, UTS and cgroup namespaces. All input is positional arguments.
# Usage: sandbox-setup.sh ROOT NODE BUILDER MODULES INPUT NODE_ARGUMENT...
# sandbox-start.mjs writes "ready" to file descriptor 4 as the last step.
set -euo pipefail
PATH=/usr/bin:/bin

fail() {
  echo "sandbox-setup: $1" >&2
  exit 1
}

# Set "inherited" to each descriptor above 4 that a new program would get.
find_inherited() {
  local path fd key value
  inherited=()
  for path in /proc/self/fd/*; do
    fd=${path##*/}
    [[ $fd =~ ^[0-9]+$ ]] || fail 'cannot list the open descriptors'
    # The shell opened the list itself, and that descriptor is gone now. -L
    # examines the entry. -e follows it, and can fail for an open descriptor.
    if ((fd <= 4)) || [[ ! -L $path ]]; then continue; fi
    while read -r key value; do
      # 02000000 is close-on-exec. The shell keeps this script open that way.
      if [[ $key == flags: ]] && ! ((8#$value & 8#2000000)); then
        inherited+=("$fd")
      fi
    done < "/proc/self/fdinfo/$fd"
  done
}

# A caller can leave files and sockets open. This needs bash: a POSIX shell
# need not close a descriptor above 9.
find_inherited
for fd in "${inherited[@]}"; do
  exec {fd}>&-
done
find_inherited
((${#inherited[@]} == 0)) || fail "descriptor ${inherited[*]} stays open"

root=$1
node=$2
builder=$3
modules=$4
input=$5
shift 5
start=${0%/*}/sandbox-start.mjs

bind_read_only() {
  mount --bind -o ro,nosuid,nodev "$1" "$2"
}

hostname sandbox
mount --make-rprivate /
mount -t tmpfs -o size=1m,nosuid,nodev,mode=0755 tmpfs "$root"
cd "$root"
mkdir -p usr/lib usr/bin app/builder app/node_modules dev input old proc
bind_read_only /usr/lib usr/lib
ln -s usr/lib lib
if [[ -d /usr/lib64 ]]; then
  mkdir usr/lib64
  bind_read_only /usr/lib64 usr/lib64
  ln -s usr/lib64 lib64
fi
: > usr/bin/setpriv
: > usr/bin/umount
: > app/node
: > app/start.mjs
: > dev/null
: > dev/urandom
bind_read_only /usr/bin/setpriv usr/bin/setpriv
bind_read_only /usr/bin/umount usr/bin/umount
bind_read_only "$node" app/node
bind_read_only "$start" app/start.mjs
bind_read_only "$builder" app/builder
bind_read_only "$modules" app/node_modules
bind_read_only "$input" input
mount -t proc -o ro,nosuid,nodev,noexec proc proc
mount --bind /dev/null dev/null
mount --bind /dev/urandom dev/urandom

/usr/sbin/pivot_root . old
cd /
/old/usr/bin/mount -o remount,bind,ro,nosuid,nodev /
# umount reads /proc, so /proc goes last. Lazy: the shell itself still runs from
# the old file system.
/usr/bin/umount -l /old
/usr/bin/umount -l /proc
if [[ -e /old/usr || -e /proc/self ]]; then
  fail 'the host file system is still visible'
fi

# -c gives an empty environment.
exec -c /usr/bin/setpriv --no-new-privs --inh-caps=-all --ambient-caps=-all \
  --bounding-set=-all -- /app/node "$@"
