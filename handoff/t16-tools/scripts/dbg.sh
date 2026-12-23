unset JAVA_TOOL_OPTIONS _JAVA_OPTIONS JDK_JAVA_OPTIONS
S=/tmp/frk/w; rm -rf $S; mkdir -p $S; cp ${1:-/tmp/frk/stage}/copperline.dsn ${1:-/tmp/frk/stage}/freerouting.json $S/
cd $S; /usr/lib/jvm/java-25-openjdk-amd64/bin/java -agentlib:jdwp=transport=dt_socket,server=y,suspend=y,address=127.0.0.1:5055 -Xmx2048m -cp "/root/fr/lib/*" app.freerouting.cli.FreeroutingCli -de $S/copperline.dsn -do $S/copperline.ses --user_data_path=$S --usage_and_diagnostic_data.disable_analytics=true --logging.console.level=ERROR > /tmp/fr-out.log 2>&1 & 
sleep 1.5; (echo "stop at app.freerouting.io.specctra.SesTracePath:110"; echo cont; sleep 15; cat /tmp/dbg.cmd; sleep 2; echo exit) | timeout 60 jdb -connect com.sun.jdi.SocketAttach:hostname=127.0.0.1,port=5055 2>&1 | cut -c1-600; kill %1
