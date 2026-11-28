"""Capture a native Vulkan Foundry frame with the caller's level, camera and view options."""
import subprocess


def capture(app, options, path, log=None):
    result = subprocess.run([app, *options, "--capture", path], capture_output=True, text=True)
    if log is not None:
        log.write_text(result.stderr)
    if result.returncode or "GPU: vulkan" not in result.stderr:
        raise RuntimeError(f"Failed to capture {path} with Vulkan: {result.stderr}")
