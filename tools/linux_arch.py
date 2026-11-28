"""Names used by native Linux builds, Node.js and AppImage."""
import platform


def linux_arch(machine=None):
    machine = (machine or platform.machine()).lower()
    if machine in ('x86_64', 'amd64'):
        return 'x86_64'
    if machine in ('aarch64', 'arm64'):
        return 'aarch64'
    raise ValueError('Unsupported Linux architecture: ' + machine)


def node_platform(machine=None):
    return 'linux-arm64' if linux_arch(machine) == 'aarch64' else 'linux-x64'
