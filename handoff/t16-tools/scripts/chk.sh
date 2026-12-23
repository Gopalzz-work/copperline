cd /home/user/copperline
bash .github/checks/engine-coverage.sh > /tmp/coverage.log 2>&1; echo rc $? >> /tmp/coverage.log
bash .github/checks/engine-static.sh > /tmp/static.log 2>&1; echo rc $? >> /tmp/static.log
