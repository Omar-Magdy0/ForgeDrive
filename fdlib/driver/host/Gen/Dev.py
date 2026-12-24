def LoadDevMeta(ctx):
    import platform
    import struct
    import sys
    import os

    device = ctx["device"]
    machine = platform.machine().lower()
    system = platform.system().upper()

    # Normalize common host architecture names.
    cpuCoreMap = {
        "x86_64": "X86_64",
        "amd64": "X86_64",
        "i386": "X86",
        "i686": "X86",
        "aarch64": "AARCH64",
        "arm64": "AARCH64",
        "armv7l": "ARMV7",
        "riscv64": "RISCV64",
        "riscv32": "RISCV32",
        "ppc64le": "PPC64LE",
    }

    osMap = {
        "LINUX": "LINUX",
        "WINDOWS": "WINDOWS",
        "DARWIN": "MACOS",
        "FREEBSD": "FREEBSD",
        "OPENBSD": "OPENBSD",
        "NETBSD": "NETBSD",
    }

    device.update({
        # Identity
        "vendor": None,
        "family": "HOST",
        "part": platform.node(),

        # CPU / architecture
        "cpuCore": cpuCoreMap.get(machine, machine.upper()),
        "cpuArch": machine.upper(),
        "cpuWordBits": struct.calcsize("P") * 8,
        "ptrBits": struct.calcsize("P") * 8,
        "endianness": sys.byteorder.upper(),

        # CPU capabilities: don't guess hardware features.
        "fpu": None,
        "hasFpu": None,
        "hasDsp": None,
        "hasMpu": None,

        # Host OS
        "os": osMap.get(system, system),
        "osName": platform.system(),
        "osRelease": platform.release(),
        "osVersion": platform.version(),
        "osMachine": platform.machine(),
        "hostname": platform.node(),

        # Runtime environment
        "pythonVersion": platform.python_version(),
        "pythonImplementation": platform.python_implementation(),
        "pythonCompiler": platform.python_compiler(),
        "pythonBits": struct.calcsize("P") * 8,
        "libc": platform.libc_ver(),
        "executable": sys.executable,

        # Useful build-environment information
        "cwd": os.getcwd(),
        "cpuCnt": os.cpu_count(),
    })
    # Additional Linux-specific information.
    if system == "LINUX":
        try:
            info = platform.freedesktop_os_release()
            device["distro"] = info.get("ID")
            device["distroVersion"] = info.get("VERSION_ID")
            device["distroName"] = info.get("PRETTY_NAME")
        except (AttributeError, OSError):
            device["distro"] = None
            device["distroVersion"] = None
            device["distroName"] = None
