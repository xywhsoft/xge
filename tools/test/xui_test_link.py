"""White-box XUI checks against one set of XGE build objects.

Use the public import library for uninstrumented client tests. GNU ld --wrap
has to see the references inside XUI for command recording and fault tests.
Never copy the recorder into an installed header, SDK or release image.
"""
from pathlib import Path
import os
import re
import runpy


def recorder_inputs(root):
    tests = root / "tests/xui"
    return [Path(__file__).resolve(), tests / "run_internal.py",
            tests / "xui_test_recorder.c", tests / "xui_test_recorder.h",
            tests / "xui_test_draw.c", root / "src/xui/core/xui_resource_group.h",
            root / "src/xui/core/xui_native_draw.h"]


def recorder_flags(root):
    return runpy.run_path(str(root / "tests/xui/run_internal.py"))["recorder_flags"]()


def uses_recorder(root, case):
    return runpy.run_path(str(root / "tests/xui/run_internal.py"))["includes_recorder"](case.resolve())


def host_wrapper(case, out):
    """Bind generated, typed XRT slots before entering a standalone test."""
    text = case.read_text(encoding="utf-8-sig")
    if "xgeHostXrtBind(" in text:
        return case
    wrapper = out / (case.stem + "-host.c")
    invoke = "test_entry(argc,argv)" if re.search(r"\bmain\s*\(\s*int\b", text) else "test_entry()"
    wrapper.write_text('''#ifndef XRT_MODULE_ALL
#define XRT_MODULE_ALL
#endif
#include "extlibs/xrt/xrt.h"
#include "xge_host_xrt.h"
#include <xge_host_xrt_contract.h>
#include <assert.h>
#include <string.h>
static xge_host_xrt_proc testResolve(void* user, const char* name)
{
    (void)user;
#define XGE_HOST_XRT_SLOT(symbol) if (!strcmp(name,#symbol)) return (xge_host_xrt_proc)&symbol;
#include <xge_host_xrt_slots.inc>
#undef XGE_HOST_XRT_SLOT
    return NULL;
}
#define main test_entry
#include "''' + case.as_posix() + '''"
#undef main
int main(int argc,char** argv)
{
    (void)argc;(void)argv;
    const xge_host_xrt_contract_t contract = XGE_HOST_XRT_LOCAL_CONTRACT_INIT;
    assert(xgeHostXrtBind(&contract,testResolve,NULL,NULL)==XGE_HOST_XRT_OK);
    return ''' + invoke + ''';
}
''', encoding="utf-8")
    return wrapper


def object_inputs(root, engine):
    response = engine / "link.rsp"
    return [*recorder_inputs(root), response,
            *(root / name for name in _objects(response) if name.endswith(".o"))]


def _objects(response):
    # Each argument has its own quoted line in the XGE builder's response.
    import json
    lines = [json.loads(line) for line in response.read_text(encoding="utf-8").splitlines()]
    if lines[:2] != ["-shared", "-o"]:
        raise ValueError(f"Unexpected SDK link command in {response}")
    return [name for name in lines[3:] if not name.startswith(("-Wl,--out-implib,", "-Wl,-soname,"))]


def host_objects(root, engine, out):
    """Use the same XRT host contract and SDK objects as the selected library."""
    objects = [str(root / v) if v.endswith(".o") else v for v in _objects(engine / "link.rsp")]
    response = out / (engine.name + "-recorded.rsp")
    response.write_text("".join('"' + name.replace("\\", "/") + '"\n' for name in objects),
                        encoding="utf-8")
    return [*host_recording(root), "@" + str(response)]


def host_recording(root):
    includes = ["-I" + str(root / v[2:]) for v in
                (root / "config/includes.rsp").read_text().splitlines() if v.startswith("-I")]
    return ["-UXGE_DLL", "-UXUI_DLL", "-DXRT_MODULE_ALL=", "-Wno-unused-parameter",
            "-Wno-unused-function", "-Wno-cast-function-type", *includes,
            *(["-DXRT_USE_SHARED=", "-lcomctl32", "-lopengl32"] if os.name=="nt" else []),
            *recorder_flags(root)]
