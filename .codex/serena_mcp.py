"""Start Serena over stdio in a restricted Codex workspace."""
import asyncio
import os
from pathlib import Path
import shutil
import socket
import sys

# Use the interpreter installed with the Serena CLI (uv tool install).
script = Path(__file__).resolve()
os.chdir(script.parents[1])
if not sys.flags.isolated:
    cli = shutil.which('serena')
    if not cli:
        sys.exit('Serena must be installed on PATH')
    python = Path(cli).resolve().with_name('python')
    os.execv(python, [str(python), '-I', str(script)])


# A denied socketpair write silently loses asyncio's worker-thread wakeups.
# Bound the selector wait only when this sandbox blocks that notification.
a, b = socket.socketpair()
with a, b:
    try:
        a.send(b'x')
    except PermissionError:
        class StdioPolicy(asyncio.DefaultEventLoopPolicy):
            def new_event_loop(self):
                loop = super().new_event_loop()

                def tick():
                    loop.call_later(0.05, tick)

                tick()
                return loop

        asyncio.set_event_loop_policy(StdioPolicy())

home = Path('.serena/cache/codex-mcp').resolve()
home.mkdir(parents=True, exist_ok=True)
os.environ['SERENA_HOME'] = str(home)
config = home / 'serena_config.yml'
if not config.exists():
    clangd = shutil.which('clangd')
    if not clangd:
        sys.exit('clangd must be installed on PATH')
    import json
    config.write_text(json.dumps({
        'projects': [], 'language_backend': 'LSP',
        'ls_specific_settings': {'cpp': {'ls_path': clangd}},
    }))

from serena.cli import top_level
top_level(args=['start-mcp-server', '--project-from-cwd', '--context=codex',
                '--agent-interface=tools', '--enable-web-dashboard=false',
                '--open-web-dashboard=false'])
