#!/bin/sh
exec /usr/lib/jvm/java-25-openjdk-amd64/bin/java -cp "/root/fr/lib/*" app.freerouting.cli.FreeroutingCli "$@"
