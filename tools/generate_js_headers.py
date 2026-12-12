"""Regenerate the checked-in 32-bit Micro QuickJS tables for Amber."""

import argparse
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("engine", type=Path, help="Checkout of BruceDevices/mquickjs at tag 0.0.6")
    parser.add_argument("--cc", nargs=argparse.REMAINDER, default=["cc"],
                        help="Host C compiler command (put this option last)")
    args = parser.parse_args()
    engine = args.engine.resolve()
    output = Path(__file__).resolve().parents[1] / "include"
    output.mkdir(exist_ok=True)

    # Keep the engine's standard library and add one Amber timing primitive.
    # The desktop CLI's file loader and timer/event bindings have no firmware equivalent.
    stdlib = (engine / "mqjs_stdlib.c").read_text(encoding="utf-8")
    bindings = (
        '    JS_CFUNC_DEF("gc", 0, js_gc),\n'
        '    JS_CFUNC_DEF("load", 1, js_load),\n'
        '    JS_CFUNC_DEF("setTimeout", 2, js_setTimeout),\n'
        '    JS_CFUNC_DEF("clearTimeout", 1, js_clearTimeout),'
    )
    if stdlib.count(bindings) != 1:
        parser.error("Unexpected mquickjs standard library: use the 0.0.6 checkout")
    stdlib = stdlib.replace(bindings, '    JS_CFUNC_DEF("delay", 1, amber_js_delay),')
    with tempfile.TemporaryDirectory() as work:
        source = Path(work) / "stdlib.c"
        source.write_text(stdlib, encoding="utf-8")
        generator = Path(work) / ("gen.exe" if sys.platform == "win32" else "gen")
        subprocess.run(
            [*args.cc, "-O2", "-I", str(engine), str(source),
             str(engine / "mquickjs_build.c"), "-o", str(generator)],
            check=True,
        )
        for name, flags in [("mquickjs_atom.h", ["-a"]), ("amber_js_stdlib.h", [])]:
            generated = subprocess.check_output([str(generator), *flags, "-m32"])
            (output / name).write_bytes(generated.replace(b"\r\n", b"\n"))


if __name__ == "__main__":
    main()
