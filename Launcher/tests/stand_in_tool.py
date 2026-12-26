"""For launcher_test: answers like a tool of tools\\ does. Its arguments come back, or it waits until it is told to stop."""
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'tools'))
import dw5_common as c      # noqa: E402


def main(args):
    if args[0] == 'echo':
        c.progress(1, 4, 'one of four')
        c.log('a line')
        return {'args': args[1:]}
    if args[0] == 'wait':
        for i in range(600):
            c.check_cancel()
            c.progress(i, 600, 'waiting')
            time.sleep(0.05)
    if args[0] == 'fail':
        raise c.UserError('it went wrong \u4e2d')
    if args[0] == 'crash':
        os._exit(9)
    return {}


c.run_tool(main)
