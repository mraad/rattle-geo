#!/usr/bin/env bash
# Builds the program that answers questions and copies it to ~/rattle-geo-mcp/cli on a machine with Rattle.
# A folder of its own, since on.sh replaces ~/rattle-work/geo. So don't run it where one of your jobs uses that folder.
#
#   server/install.sh HOST
set -euo pipefail
cd "$(dirname "$0")/.."
host=${1:?which machine?}
./on.sh "$host" 'set -euo pipefail
bazel build //cli > ../install.log 2>&1 || { tail -30 ../install.log; bazel shutdown; exit 1; }
mkdir -p ~/rattle-geo-mcp
cp -f bazel-bin/cli/cli ~/rattle-geo-mcp/cli.new
mv -f ~/rattle-geo-mcp/cli.new ~/rattle-geo-mcp/cli
bazel shutdown
echo "installed: ~/rattle-geo-mcp/cli"'
