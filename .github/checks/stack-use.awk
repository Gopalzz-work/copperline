# Read GCC call graphs (-fcallgraph-info=su) and check the use of the stack.
#   awk -v frame=16384 -v path=32768 -v known=<file> -f stack-use.awk *.ci
# A frame may have at most `frame` bytes, and a call path less than `path`
# bytes. A function that calls itself, also through other functions, and an
# array without a fixed limit are not permitted. Functions of the C library and
# calls through a pointer are not in the sum. The exit status is 1 after a
# finding, and 2 if there is nothing to check.

function field(line, name,    at, rest) {
  at = index(line, name ": \"")
  if (at == 0) return ""
  rest = substr(line, at + length(name) + 3)
  return substr(rest, 1, index(rest, "\"") - 1)
}

# The name without directories and without the suffix of a compiler copy.
function short(name) {
  sub(/^.*\//, "", name)
  sub(/\.(constprop|isra|part|cold)\..*$/, "", name)
  sub(/\.cold$/, "", name)
  return name
}

function finding(text) {
  print "stack-use: " text
  findings++
}

# The bytes of the deepest path from a function. below has the deepest path that
# does not go through a function that is above the limit itself.
function depth(name,    list, count, i, down) {
  if (name in total) return total[name]
  if (name in active) {
    finding(short(name) " calls itself")
    return 0
  }
  active[name] = 1
  worst[name] = 0
  below[name] = 0
  count = split(calls[name], list, SUBSEP)
  for (i = 2; i <= count; i++) {
    down = depth(list[i])
    if (down > worst[name]) worst[name] = down
    if (down < path && down >= below[name]) {
      below[name] = down
      next_call[name] = list[i]
    }
  }
  delete active[name]
  total[name] = bytes[name] + worst[name]
  return total[name]
}

function route(name,    text) {
  text = short(name) " " (bytes[name] + 0)
  while (name in next_call) {
    name = next_call[name]
    text = text " > " short(name) " " (bytes[name] + 0)
  }
  return text
}

BEGIN {
  while (known != "" && (getline line < known) > 0) {
    if (line !~ /^#/ && split(line, word, " ") == 2) permitted[word[1]] = word[2] + 0
  }
}

/^node:/ {
  name = field($0, "title")
  label = field($0, "label")
  if (match(label, /[0-9]+ bytes \([a-z,]+\)/)) {
    split(substr(label, RSTART, RLENGTH), part, " ")
    if (!(name in bytes)) functions++
    if (!(name in bytes) || part[1] + 0 > bytes[name]) bytes[name] = part[1] + 0
    if (part[3] == "(dynamic)") finding(short(name) " has an array without a fixed limit")
  }
}

/^edge:/ {
  from = field($0, "sourcename")
  to = field($0, "targetname")
  if (!((from, to) in seen)) {
    seen[from, to] = 1
    calls[from] = calls[from] SUBSEP to
  }
}

END {
  if (functions == 0) {
    print "stack-use: no function was measured"
    exit 2
  }
  for (name in bytes) {
    if (bytes[name] > most) { most = bytes[name]; widest = name }
    if (bytes[name] > frame) finding(short(name) " has a frame of " bytes[name] " bytes, the limit is " frame)
    depth(name)
    own = bytes[name] + below[name]
    if (own > deepest) { deepest = own; longest = name }
    if (own < path) continue
    if (short(name) in permitted && own <= permitted[short(name)]) {
      used[short(name)] = 1
      print "stack-use: known path, " own " bytes: " route(name)
    } else {
      finding("a path has " own " bytes, it must be less than " path ": " route(name))
    }
  }
  for (name in permitted) {
    if (!(name in used)) print "stack-use: note: " name " is below the limit now, remove it from the list"
  }
  print "stack-use: " functions " functions, largest frame " most " (" short(widest) "), deepest path " deepest " (" short(longest) ")"
  exit findings > 0 ? 1 : 0
}
