"""Exercise the production C build scheduler with tiny generated programs and a real compiler.

Only process launching/resource lookup are bridged to Python. Generation, cancellation,
receipts, repair, linking and publication run through runtime/gamebuild.c and the real cache.
No game assets or downloaded toolchains are needed (CC/CXX default to clang/clang++).
"""
import ctypes as ct
import hashlib
import os
from pathlib import Path
import shlex
import shutil
import signal
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parent.parent
BRIDGE = r'''
#include "platform.h"
#include <chrono>
#include <thread>
#include <filesystem>
#include <string>
#include <cstdio>
#include <cstring>
static std::string root;
static intptr_t (*start_cb)(const char *const *, const char *, bool);
static int (*wait_cb)(intptr_t, bool);
static void (*kill_cb)(intptr_t);
extern "C" void test_init(const char *r, intptr_t (*s)(const char *const *,const char *,bool),
                          int (*w)(intptr_t,bool), void (*k)(intptr_t)) { root=r;start_cb=s;wait_cb=w;kill_cb=k; }
extern "C" bool rt_resource(const char *,const char *dev,char *out,size_t n) {
    if(!dev)return false;
    std::string p=root+"/"+dev;
    return std::filesystem::exists(std::filesystem::u8path(p)) && snprintf(out,n,"%s",p.c_str())<(int)n;
}
extern "C" bool rt_dev_mode() { return false; }
static uint64_t g_ram;
extern "C" void test_set_ram(uint64_t r) { g_ram = r; }
extern "C" void plat_system_info(PlatSysInfo *si) { memset(si, 0, sizeof *si); si->ram = g_ram; }
extern "C" uint64_t plat_now_ns() { return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
extern "C" void plat_sleep_until_ns(uint64_t t) { auto now=plat_now_ns(); if(t>now)std::this_thread::sleep_for(std::chrono::nanoseconds(t-now)); }
extern "C" intptr_t plat_spawn(const char *const *a,const char *l,bool append) { return start_cb(a,l,append); }
extern "C" intptr_t plat_spawn_no_cfg(const char *const *a,const char *l,bool append,unsigned long *e) { if(e)*e=0; return start_cb(a,l,append); }
extern "C" int plat_proc_wait(intptr_t p,bool block) { return wait_cb(p,block); }
extern "C" void plat_proc_kill(intptr_t p) { kill_cb(p); }
'''
GENERATOR = r'''
import pathlib,sys,time
name,source,base,out=sys.argv[1:5]
out=pathlib.Path(out);out.mkdir(parents=True,exist_ok=True)
for i in range(3):
    (out/f'{name}_{i:03}.c').write_text(f'int {name}_{i:03}(void) {{ return {i}; }}\n')
    print(f'{name}: progress {i+1}/3 files {i+1}',file=sys.stderr,flush=True)
    time.sleep(.03)
(out/f'{name}_table.c').write_text(f'int {name}_table(void) {{ return 3; }}\n')
'''

with tempfile.TemporaryDirectory() as temporary:
    tmp = Path(temporary).resolve()
    resources, game = tmp/'resources', tmp/'game'
    (resources/'runtime/hle').mkdir(parents=True)
    (resources/'tools').mkdir()
    (resources/'build').mkdir()
    (game/'exefs').mkdir(parents=True)
    for name in ('cpu.h','simd.h','simd_fp.h','gamelib.h'):
        (resources/'runtime'/name).write_text('/* fixture header */\n')
    (resources/'tools/gamelib_entry.c').write_text('int cache_entry(void) { return 0; }\n')
    (resources/'runtime/hle/hle_symbols.txt').write_text('fixture\n')
    main = b'NSO0' + bytes(0x3c) + bytes.fromhex('0123456789abcdef') + bytes(0x18) + b'fixture main'  # (the build ID: the library id)
    (game/'exefs/main').write_bytes(main)
    (game/'exefs/sdk').write_bytes(b'fixture sdk')
    generator = tmp/'generator.py'; generator.write_text(GENERATOR)
    cc = shlex.split(os.environ.get('CC','clang'))
    cxx = shlex.split(os.environ.get('CXX','clang++'))
    compiler = shutil.which(cc[0]); assert compiler
    relocated = tmp/'relocated'/Path(compiler).name
    # The native helper receives its normal argv; the process bridge invokes the fixture script.
    os.environ['LARECOMP_GEN'] = str(generator)
    os.environ['LARECOMP_CC'] = compiler
    if os.name == 'nt':
        stub=tmp/'stub.c'; stub.write_text('int fixture_export;\n')
        subprocess.run(cc+[str(stub),'-shared','-Wl,--out-implib,'+str(resources/'build/skywardrecomp.dll.a'),
                           '-o',str(tmp/'stub.dll')],check=True)
    objects=[]
    for source in ('runtime/gamebuild.c',):
        obj=tmp/(Path(source).stem+'.o'); objects.append(str(obj))
        subprocess.run(cc+['-std=gnu11','-fPIC','-Iruntime','-DGAMELIB_ID="cache-fixture"',
                           '-DGAMELIB_CFLAGS="-O0 -fPIC"','-DGAMELIB_SHARED="-shared"',
                           '-c',source,'-o',str(obj)],cwd=ROOT,check=True)
    bridge=tmp/'bridge.cpp'; bridge.write_text(BRIDGE)
    libfile=tmp/('scheduler.dll' if os.name=='nt' else 'scheduler.so')
    subprocess.run(cxx+['-shared','-fPIC','-pthread','-std=c++17','-Iruntime','-x','c++',str(bridge),
                        'runtime/build_cache.cpp','-x','none',*objects,'-o',str(libfile)]+
                   (['-Wl,--export-all-symbols'] if os.name=='nt' else []),cwd=ROOT,check=True)
    dll_search = os.add_dll_directory(str(Path(compiler).parent)) if os.name == 'nt' else None
    library=ct.CDLL(str(libfile))
    SPAWN=ct.CFUNCTYPE(ct.c_ssize_t,ct.POINTER(ct.c_char_p),ct.c_char_p,ct.c_bool)
    WAIT=ct.CFUNCTYPE(ct.c_int,ct.c_ssize_t,ct.c_bool)
    KILL=ct.CFUNCTYPE(None,ct.c_ssize_t)
    PROGRESS=ct.CFUNCTYPE(None,ct.c_double,ct.c_char_p)
    CANCEL=ct.CFUNCTYPE(ct.c_bool)
    class Options(ct.Structure):
        _fields_=[('progress',PROGRESS),('jobs',ct.c_int),('cancelled',CANCEL)]
    processes={}; launched=[]; next_id=0; fail_compile=False; fail_link=False; oom_compiles=0; max_parallel=0
    @SPAWN
    def spawn(args, log, append):
        global next_id, fail_compile, fail_link, oom_compiles, max_parallel
        command=[];i=0
        while args[i]: command.append(args[i].decode()); i+=1
        launched.append(command.copy())
        # The relocated compiler has identical bytes; invoke the installed copy with its platform resources.
        if command[0] == str(relocated): command[0] = compiler
        if command[0]==str(generator): command=[sys.executable,*command]
        elif (fail_compile and '-c' in command) or (fail_link and '-c' not in command):
            fail_compile=fail_link=False
            command=[sys.executable,'-c','import sys;print("noise line");print("unit.c:3:5: error: synthetic failure");print("1 error generated.");sys.exit(7)']
        elif oom_compiles and '-c' in command:  # the compiler gives up for lack of memory
            oom_compiles-=1
            command=[sys.executable,'-c','import sys,time;time.sleep(1);print("fatal error: out of memory allocating 1 bytes");sys.exit(9)']  # (slow: both are running together when the first is noticed, as under real memory pressure; fast ones made the pool drop to 1 before the second started, a real "alone" failure)
        if '-c' in command or fail_link:
            max_parallel=max(max_parallel,1+sum(1 for q in processes.values() if q.poll() is None and '-c' in q.args))  # compilers only (the generator runs too)
        stream=open(log.decode(),'ab' if append else 'wb')
        try:
            p=subprocess.Popen(command,stdout=stream,stderr=subprocess.STDOUT,
                creationflags=subprocess.CREATE_NO_WINDOW if os.name=='nt' else 0,
                start_new_session=os.name!='nt')
        finally: stream.close()
        next_id+=1; processes[next_id]=p; return next_id
    @WAIT
    def wait(pid,block):
        p=processes[pid]; result=p.wait() if block else p.poll()
        if result is None:return -1
        del processes[pid];return result
    @KILL
    def kill(pid):
        p=processes.pop(pid)
        if p.poll() is None:
            if os.name=='nt': subprocess.run(['taskkill','/PID',str(p.pid),'/T','/F'],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
            else: os.killpg(p.pid,signal.SIGKILL)
        p.wait()
    @PROGRESS
    def progress(fraction,step): pass
    cancel_enabled=True
    work=game/'.gamebuild'
    @CANCEL
    def cancelled():
        return (cancel_enabled and (work/'main.generation').exists() and (work/'sdk.generation').exists()
                and len(list(work.glob('*.receipt')))>=2)
    options=Options(progress,1,cancelled)
    library.test_init.argtypes=[ct.c_char_p,SPAWN,WAIT,KILL]
    library.test_init(str(resources).encode(),spawn,wait,kill)
    library.gamebuild_run.argtypes=[ct.c_char_p,ct.POINTER(Options),ct.c_void_p,ct.c_size_t]
    library.gamebuild_run.restype=ct.c_bool
    why=ct.create_string_buffer(1024)
    def run():
        launched.clear();why.value=b''
        return library.gamebuild_run(str(game).encode(),ct.byref(options),why,len(why))
    def compiles(): return [a for a in launched if '-c' in a]
    def generators(): return [a for a in launched if a[0]==str(generator)]
    try:
        assert not run() and b'cancelled' in why.value,why.value
        assert (work/'in-progress').exists()
        saved=len(list(work.glob('*.receipt'))); assert 0<saved<9
        cancel_enabled=False
        assert run(),why.value
        assert not generators() and len(compiles())==10-saved
        assert not (work/'main').exists() and not (work/'sdk').exists() and not (work/'in-progress').exists()
        output=next(p for p in game.glob('skywardgame.*') if p.suffix!='.id')
        before=hashlib.sha256(output.read_bytes()).digest()
        (work/'main_000.o').write_bytes(b'corrupt')
        assert run(),why.value
        assert len(compiles())==2 and len(generators())==2
        (work/'main').mkdir()
        (work/'main/main_000.c').write_text('corrupt source\n')
        assert run(),why.value
        assert len(generators())==2 and len(compiles())==1
        before=hashlib.sha256(output.read_bytes()).digest() # PE link timestamps may differ after a successful relink
        fail_link=True
        assert not run() and b'link' in why.value,why.value
        assert not (work/'in-progress').exists()
        assert hashlib.sha256(output.read_bytes()).digest()==before
        (work/'sdk_000.o').write_bytes(b'corrupt')
        fail_compile=True
        assert not run() and b'unit.c:3:5: error: synthetic failure' in why.value,why.value  # the first compiler error reaches the player, not "1 error generated."
        assert hashlib.sha256(output.read_bytes()).digest()==before
        assert run(),why.value
        assert len(compiles())==2 and not generators()
        (game/'exefs/main').write_bytes(main+b'changed input')
        assert run(),why.value
        assert len(generators())==2 and len(compiles())==1
        generator.write_text(GENERATOR+'# another generator version, the same functions\n')
        assert run(),why.value
        assert len(generators())==2 and len(compiles())==1  # (the entry only: an update keeps every chunk's object)
        # Rebuild game code: the installed library stops counting, the objects stay
        library.build_cache_rebuild.argtypes=[ct.c_char_p,ct.c_char_p,ct.c_size_t]
        library.build_cache_rebuild.restype=ct.c_bool
        objs=sorted(p.name for p in work.glob('*.o'))
        assert list(game.glob('skywardgame.*.id'))
        assert library.build_cache_rebuild(str(game).encode(),why,len(why)),why.value
        assert not list(game.glob('skywardgame.*.id')) and sorted(p.name for p in work.glob('*.o'))==objs
        assert run(),why.value
        assert len(generators())==2 and len(compiles())==1 and list(game.glob('skywardgame.*.id'))
        relocated.parent.mkdir()
        shutil.copy(compiler, relocated) # contents/mode only; macOS system file flags are not part of the identity
        os.environ['LARECOMP_CC'] = str(relocated)
        assert run(),why.value
        assert len(generators())==2 and len(compiles())==1 # moving the same binary does not recompile every object
        (resources/'runtime/cpu.h').write_text('/* changed header */\n')
        assert run(),why.value
        assert len(generators())==2 and len(compiles())==9
        # memory pressure: too many compilers at once is retried with fewer, not reported as the player's failure
        (resources/'runtime/cpu.h').write_text('/* changed again */\n')
        options.jobs=4; oom_compiles=2; max_parallel=0
        assert run(),why.value
        assert len(compiles())>=9+2 and not oom_compiles
        # on its own an out-of-memory compile is a real failure, and says so
        (resources/'runtime/cpu.h').write_text('/* and again */\n')
        options.jobs=1; oom_compiles=1000
        assert not run() and b'not enough memory' in why.value and b'out of memory' in why.value,why.value
        oom_compiles=0
        # the compilers running together are limited to what the RAM holds
        for pid in list(processes): kill(pid)  # (left behind by the failed run above)
        library.test_set_ram.argtypes=[ct.c_uint64]
        library.test_set_ram(300<<20)
        options.jobs=4; max_parallel=0
        assert run(),why.value
        assert max_parallel==1,max_parallel
        library.test_set_ram(0)
        # too little free disk is refused up front, with the numbers
        (resources/'runtime/cpu.h').write_text('/* and the last */\n')
        os.environ['LARECOMP_BUILD_MIN_FREE']=str(1<<62)
        assert not run() and b'free disk space' in why.value,why.value
        del os.environ['LARECOMP_BUILD_MIN_FREE']
        assert run(),why.value
        # a source checkout (its venv's python and tools/gen.py, no bundled zig) finds clang without LARECOMP_CC
        venv_python=resources/'tools'/('venv/Scripts/python.exe' if os.name=='nt' else 'venv/bin/python')
        venv_python.parent.mkdir(parents=True); venv_python.write_text('fixture\n')
        (resources/'tools/gen.py').write_text('fixture\n')
        saved={k:os.environ.pop(k) for k in ('LARECOMP_GEN','LARECOMP_CC')}
        library.gamebuild_available.restype=ct.c_bool
        assert library.gamebuild_available(),'source checkout: no compiler found without LARECOMP_CC'
        os.environ.update(saved)
        print('Build scheduler: cancellation/resume, cleanup, repair, failed-build preservation, compiler relocation and invalidation passed')
    finally:
        for pid in list(processes): kill(pid)
        if os.name=='nt':
            import _ctypes
            _ctypes.FreeLibrary(library._handle)
            dll_search.close()
