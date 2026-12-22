#!/bin/sh
# Build the private file system of the sandbox and start Node without
# privileges. lib/sandbox.mjs starts this file inside new user, mount, network,
# PID, IPC, UTS and cgroup namespaces. All input is positional arguments.
# Usage: sandbox-setup.sh ROOT NODE BUILDER MODULES INPUT NODE_ARGUMENT...
# File descriptor 4 receives "ready" only after each step passed.
set -eu
PATH=/usr/bin:/bin
export PATH

root=$1
node=$2
builder=$3
modules=$4
input=$5
shift 5

bind_read_only() {
  mount --bind -o ro,nosuid,nodev "$1" "$2"
}

mount --make-rprivate /
mount -t tmpfs -o size=1m,nosuid,nodev,mode=0755 tmpfs "$root"
cd "$root"
mkdir -p usr/lib usr/bin app/builder app/node_modules dev input old proc
bind_read_only /usr/lib usr/lib
ln -s usr/lib lib
if [ -d /usr/lib64 ]; then
  mkdir usr/lib64
  bind_read_only /usr/lib64 usr/lib64
  ln -s usr/lib64 lib64
fi
: > usr/bin/setpriv
: > usr/bin/umount
: > app/node
: > dev/null
: > dev/urandom
bind_read_only /usr/bin/setpriv usr/bin/setpriv
bind_read_only /usr/bin/umount usr/bin/umount
bind_read_only "$node" app/node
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
if [ -e /old/usr ] || [ -e /proc/self ]; then
  echo 'sandbox-setup: the host file system is still visible' >&2
  exit 1
fi

echo ready >&4
exec 4>&-
unset PWD OLDPWD PATH
exec /usr/bin/setpriv --no-new-privs --inh-caps=-all --ambient-caps=-all \
  --bounding-set=-all -- /app/node "$@"
