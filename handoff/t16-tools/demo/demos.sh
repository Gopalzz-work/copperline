cd /tmp/w2; for p in d/*.kicad_pcb; do echo "$(basename "$p"): $(${1:-./job} "$p" "${p%_pcb}_pro" /tmp/w2/o.dsn ${2:-x} 2>&1)"; done
