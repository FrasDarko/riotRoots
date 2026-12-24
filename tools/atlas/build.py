"""Build and test the ATLAS preset while monitor.py is running. No HTTP control surface."""
import argparse
from pathlib import Path
import subprocess
import sys

here = Path(__file__).resolve().parent
repo = here.parents[1]
output = repo / 'build/atlas'


def report(state, message, tracks):
    subprocess.run([sys.executable, here / 'monitor.py', '--phase', '10', '--state', state,
                    '--note', message, '--track', *tracks], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--imgui', type=Path)
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error('Choose a positive job count')
    flags = [f'-DPRKOS_IMGUI_DIR={args.imgui.resolve()}'] if args.imgui else []
    tracks = []
    output.mkdir(parents=True, exist_ok=True)
    for name, message, command in [
        ('configure', 'Configuring the atlas preset', ['cmake', '--preset', 'atlas', *flags]),
        ('compile', 'Building the game and ATLAS tests', ['cmake', '--build', '--preset', 'atlas',
          '-j', str(args.jobs), '--target', 'seed-and-sprocket', 'atlas-tests', 'atlas-ui-tests',
          'atlas-preview-tests', 'atlas-recorder-tests']),
        ('tests', 'Running ATLAS acceptance tests', ['ctest', '--preset', 'atlas', '-R', '^atlas[.]'])]:
        tracks.append(name)
        log = output / (name + '.log')
        with log.open('w') as stream:
            report('running', message, tracks)
            try:
                result = subprocess.run(command, cwd=repo, stdout=stream, stderr=subprocess.STDOUT)
                code = result.returncode
            except (OSError, KeyboardInterrupt) as e:
                print(e, file=stream)
                code = 1
            print(f'\nBuild exit code {code}', file=stream)
        print(name, 'exit', code, log)
        if code:
            report('failed', f'{name} failed. See {log.name} on the build host.', tracks)
            return code
    report('passed', 'Build and ATLAS tests completed.', tracks)
    return 0


if __name__ == '__main__':
    sys.exit(main())
