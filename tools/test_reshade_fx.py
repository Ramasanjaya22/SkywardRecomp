"""ReShade import (runtime/reshade_import.h): scan lists presets and shaders/textures, stage copies a dropped bundle,
refuses one over the file cap, accepts a bundle with no presets, skips .ini files without Techniques=. Second half
(tools/test_reshade_fx_compile.cpp): the FX compile path (fx_compile/fx_preset over third_party/reshade_fx) with no GPU:
one-pass and two-pass (half-size intermediate) synthetic .fx compile, a missing include and a missing preset technique
are reported by name, and a .fx that calls ReShade 6's add-on-only ray tracing API is refused with the symbol named.
Needs SPIR-V headers (spirv/unified1: Vulkan-Headers / spirv-headers; SPIRV_INC overrides).
Synthetic fixtures only (no shader, preset or pack files). Run: python tools/test_reshade_fx.py (Windows: tools/venv via
.agents/run_tests.ps1)."""
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile
from concurrent.futures import ThreadPoolExecutor

root = Path(__file__).resolve().parents[1]


def build(work):
    exe = work / ('fx_probe.exe' if os.name == 'nt' else 'fx_probe')
    subprocess.run([*shlex.split(os.environ.get('CC', 'clang')), '-std=gnu11', '-O1', '-D_FILE_OFFSET_BITS=64',
                    '-Iruntime', 'tools/test_reshade_fx.c', 'runtime/reshade_import.c', '-o', str(exe)],
                   cwd=root, check=True)
    return exe


def run(exe, *args):
    p = subprocess.run([str(exe), *map(str, args)], capture_output=True, text=True, timeout=60)
    return p.returncode, p.stdout.strip()


def write(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(text if isinstance(text, bytes) else text.encode())


def bundle(base, presets=True):
    rs = base / 'reshade-shaders'
    write(rs / 'Shaders' / 'Fake.fx', 'technique Fake { }')
    write(rs / 'Shaders' / 'CShade' / 'Common.fxh', '#pragma once')
    write(rs / 'Shaders' / 'readme.txt', 'not a shader')
    write(rs / 'Textures' / 'lut.png', b'\x89PNG fake')
    if presets:
        write(base / 'B_Preset.ini', 'Techniques=Fake@Fake.fx\n[Fake.fx]\nA=1\n')
        write(base / 'A_Preset.ini', 'Techniques=Fake@Fake.fx\n')
        write(base / 'ReShade.ini', '[GENERAL]\nEffectSearchPaths=.\\\n')  # no Techniques= on line 1: skipped
    return base


GRADE = """uniform float Amount < ui_min = 0.0; > = 0.5;
texture Scene : COLOR;
sampler SceneSampler { Texture = Scene; };
void Fullscreen(uint id : SV_VertexID, out float4 position : SV_Position, out float2 uv : TEXCOORD0)
{
    uv = float2((id << 1) & 2, id & 2);
    position = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}
float4 Grade(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    return float4(tex2D(SceneSampler, uv).rgb * Amount, 1.0);
}
technique Grade { pass { VertexShader = Fullscreen; PixelShader = Grade; } }
"""
TWO_PASS = GRADE.split('\n', 1)[1].split('float4 Grade')[0] + """
texture Half { Width = BUFFER_WIDTH / 2; Height = BUFFER_HEIGHT / 2; Format = RGBA16F; };
sampler HalfSampler { Texture = Half; };
float4 Down(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target { return tex2D(SceneSampler, uv); }
float4 Up(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target { return tex2D(HalfSampler, uv) * 0.5; }
technique TwoPass {
    pass Down { VertexShader = Fullscreen; PixelShader = Down; RenderTarget = Half; }
    pass Up { VertexShader = Fullscreen; PixelShader = Up; }
}
"""
# ReShade 6 added hardware ray tracing as an add-on (C++) API, not an FX function; a preset that calls it must be
# refused by the compiler instead of being half understood.
RT_ADDON = GRADE.split('float4 Grade')[0] + """
float4 Trace(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    reshade::api::command_list::dispatch_rays(0);
    return tex2D(SceneSampler, uv);
}
technique HardwareRT { pass { VertexShader = Fullscreen; PixelShader = Trace; } }
"""


def spirv_dir():
    cands = [os.environ.get('SPIRV_INC', '')]
    cxx = shutil.which(shlex.split(os.environ.get('CXX', 'clang++'))[-1])
    if cxx:
        cands.append(str(Path(cxx).resolve().parents[1] / 'include' / 'spirv' / 'unified1'))
    cands += ['/usr/include/spirv/unified1', '/opt/homebrew/include/spirv/unified1', '/usr/local/include/spirv/unified1']
    for c in cands:
        if c and (Path(c) / 'spirv.hpp').is_file():
            return c
    raise SystemExit('SPIR-V headers (spirv/unified1/spirv.hpp) not found: install spirv-headers or set SPIRV_INC')


def build_fx(work):
    """Compile the vendored parser + the runtime's fx_compile/fx_files/fx_preset + the probe, objects in parallel."""
    exe = work / ('fx_compile_probe.exe' if os.name == 'nt' else 'fx_compile_probe')
    cxx = shlex.split(os.environ.get('CXX', 'clang++'))
    flags = ['-std=c++17', '-O0', '-Iruntime/nvn/vulkan/reshade', '-Ithird_party/reshade_fx/source', '-I' + spirv_dir()]
    if os.name == 'nt':
        flags += ['-include', 'share.h']  # MinGW needs it for the vendored _fsopen use
    srcs = sorted(Path('third_party/reshade_fx/source').glob('*.cpp')) +         [Path('runtime/nvn/vulkan/reshade') / n for n in ('fx_compile.cpp', 'fx_files.cpp', 'fx_preset.cpp')] +         [Path('tools/test_reshade_fx_compile.cpp')]
    objs = [work / (str(i) + '.o') for i in range(len(srcs))]
    with ThreadPoolExecutor(os.cpu_count() or 4) as pool:
        for f in [pool.submit(subprocess.run, [*cxx, *flags, '-c', str(s), '-o', str(o)], cwd=root, check=True)
                  for s, o in zip(srcs, objs)]:
            f.result()
    subprocess.run([*cxx, *map(str, objs), '-o', str(exe)], cwd=root, check=True)
    return exe


def run_fx(exe, *args):
    p = subprocess.run([str(exe), *map(str, args)], capture_output=True, text=True, timeout=120)
    return p.returncode, p.stdout, p.stderr


def check_fx(work):
    exe = build_fx(work)
    sh = work / 'fxroot'
    write(sh / 'grade.fx', GRADE)
    write(sh / 'two.fx', TWO_PASS)
    write(sh / 'bad.fx', '#include "missing.fxh"\n')

    code, out, err = run_fx(exe, 'compile', sh, 'grade.fx')
    assert code == 0 and 'technique Grade 1' in out and 'pass 0 1 1' in out, (out, err)

    code, out, err = run_fx(exe, 'compile', sh, 'two.fx')
    assert code == 0 and 'technique TwoPass 2' in out and 'texture Half 960x540' in out, (out, err)
    assert out.count('pass ') == 2, out

    # Shipped shaders (CAS, SMAA, MotionEstimation) use the older tex2Doffset spelling.
    write(sh / 'off.fx', GRADE.replace('tex2D(SceneSampler, uv)', 'tex2Doffset(SceneSampler, uv, int2(1, 0))'))
    code, out, err = run_fx(exe, 'compile', sh, 'off.fx')
    assert code == 0 and 'technique Grade 1' in out, (out, err)

    write(sh / 'rt.fx', RT_ADDON)
    code, out, err = run_fx(exe, 'compile', sh, 'rt.fx')
    assert code == 1 and 'dispatch_rays' in err and 'undeclared identifier' in err, (code, out, err)
    print('add-on ray tracing API rejected by the FX compiler')

    code, out, err = run_fx(exe, 'compile', sh, 'bad.fx')
    assert code == 1 and 'missing.fxh' in err, (code, err)

    write(sh / 'ok.ini', 'Techniques=Grade@grade.fx,TwoPass@two.fx\n')
    code, out, err = run_fx(exe, 'preset', sh, 'ok.ini')
    assert code == 0 and out.split() == ['ok', 'Grade', 'ok', 'TwoPass'], (out, err)

    write(sh / 'gone.ini', 'Techniques=Grade@grade.fx,Gone@grade.fx\n')
    code, out, err = run_fx(exe, 'preset', sh, 'gone.ini')
    assert code == 1 and 'Missing technique Gone in grade.fx' in out, out

    write(sh / 'noshader.ini', 'Techniques=Grade@nothere.fx\n')
    code, out, err = run_fx(exe, 'preset', sh, 'noshader.ini')
    assert code == 1 and 'Missing shader nothere.fx' in out, out

    write(sh / 'empty.ini', '[grade.fx]\nAmount=1\n')
    code, out, err = run_fx(exe, 'preset', sh, 'empty.ini')
    assert code == 1 and 'missing Techniques' in out, out

    check_defaults(exe)


DEFAULTS = root / 'third_party' / 'reshade_defaults'


def check_defaults(exe):
    """The set the app ships: every file has its license, is listed in NOTICES.md, and compiles with the real FX compiler."""
    notices = (DEFAULTS / 'NOTICES.md').read_text()
    files = sorted(p for p in (DEFAULTS / 'shaders').rglob('*') if p.is_file())
    assert files and {p.suffix for p in files} <= {'.fx', '.fxh'}, files
    for p in files:
        text = p.read_text(errors='replace')
        rel = p.relative_to(DEFAULTS).as_posix()
        assert f'`{rel}`' in notices or rel in ('shaders/ReShade.fxh', 'shaders/ReShadeUI.fxh'), f'{rel} is not in NOTICES.md'
        own = "SkywardRecomp's own" in text[:200]
        assert own or ('Permission is hereby granted, free of charge' in text and 'Copyright' in text), \
            f'{rel}: no MIT text and copyright: not shippable'
    for name in ('ReShade.fxh', 'ReShadeUI.fxh'):
        assert f'`shaders/{name}`' in notices, name
    for p in files:
        if p.suffix == '.fx':
            code, out, err = run_fx(exe, 'compile', DEFAULTS / 'shaders', p.name)
            assert code == 0 and 'technique ' in out, (p.name, out, err)
    presets = sorted((DEFAULTS / 'presets').glob('*.ini'))
    assert presets, 'no preset in the default set'
    with tempfile.TemporaryDirectory(prefix='reshade-defaults-') as tmp:  # (the probe reads presets from inside its root)
        roots = Path(tmp) / 'shaders'
        shutil.copytree(DEFAULTS / 'shaders', roots)
        for ini in presets:
            assert ini.read_text().startswith('Techniques='), ini.name
            shutil.copy(ini, roots / ini.name)
            code, out, err = run_fx(exe, 'preset', roots, ini.name)
            assert code == 0 and out.split()[::2] == ['ok'] * (len(out.split()) // 2) and out.strip(), (ini.name, out, err)
    assert (DEFAULTS / 'version.txt').read_text().strip().isdigit()
    print('default ReShade set: licensed, listed, compiles, presets resolve')


def main():
    with tempfile.TemporaryDirectory(prefix='reshade-fx-') as tmp:
        work = Path(tmp)
        check_fx(work)
        exe = build(work)

        # First scan creates the folders and finds nothing.
        data = work / 'data'
        data.mkdir()
        code, out = run(exe, 'scan', data)
        assert code == 0 and out == 'shaders|0\ntextures|0', out
        for sub in ('presets', 'shaders', 'textures'):
            assert (data / 'reshade' / sub).is_dir(), sub

        # Stage a bundle (also inside a wrapper folder, the way an extracted archive lands), then scan it.
        src = bundle(work / 'drop' / 'Henriko')
        code, out = run(exe, 'stage', data, work / 'drop')
        assert code == 0 and out == 'OK|2', out
        assert (data / 'reshade' / 'shaders' / 'CShade' / 'Common.fxh').is_file()
        assert (data / 'reshade' / 'textures' / 'lut.png').is_file()
        assert not (data / 'reshade' / 'shaders' / 'readme.txt').exists()
        assert not (data / 'reshade' / 'presets' / 'ReShade.ini').exists()
        code, out = run(exe, 'scan', data)
        assert out == 'preset|A_Preset\npreset|B_Preset\nshaders|2\ntextures|1', out
        # The runtime selects presets by the exact name "<stem>.ini", so a "Foo.INI" must not be listed.
        write(data / 'reshade' / 'presets' / 'C_Upper.INI', 'Techniques=Fake@Fake.fx\n')
        code, out = run(exe, 'scan', data)
        assert 'C_Upper' not in out and 'preset|B_Preset' in out, out

        # The ON/OFF choice survives a restart through reshade/enabled.txt; missing or garbled reads as off.
        code, out = run(exe, 'wanted', data)
        assert code == 0 and out == 'wanted|0', out
        assert run(exe, 'remember', data, 1)[0] == 0
        assert (data / 'reshade' / 'enabled.txt').read_bytes() == b'1'
        code, out = run(exe, 'wanted', data)
        assert out == 'wanted|1', out
        write(data / 'reshade' / 'enabled.txt', 'garbage')
        code, out = run(exe, 'wanted', data)
        assert out == 'wanted|0', out
        assert run(exe, 'remember', data, 0)[0] == 0
        code, out = run(exe, 'wanted', data)
        assert out == 'wanted|0', out

        # The app's default set: copied once per version, never over a file, a deleted file stays deleted.
        dset = work / 'defaults'
        write(dset / 'version.txt', '1\n')
        write(dset / 'shaders' / 'A.fx', 'a')
        write(dset / 'shaders' / 'sub' / 'B.fxh', 'b')
        write(dset / 'shaders' / 'notes.txt', 'not a shader')
        write(dset / 'textures' / 't.png', b'x')
        write(dset / 'presets' / 'P.ini', 'Techniques=A@A.fx\n')
        write(dset / 'NOTICES.md', 'notices')
        sd = work / 'seeded'
        sd.mkdir()
        write(sd / 'reshade' / 'shaders' / 'A.fx', 'mine')  # the player's own file with the same name
        code, out = run(exe, 'seed', sd, dset)
        assert code == 0 and out == 'seed|1|4', out  # B.fxh, t.png, P.ini, NOTICES.md; A.fx untouched
        assert (sd / 'reshade' / 'shaders' / 'A.fx').read_text() == 'mine'
        assert (sd / 'reshade' / 'shaders' / 'sub' / 'B.fxh').read_text() == 'b'
        assert not (sd / 'reshade' / 'shaders' / 'notes.txt').exists()
        assert (sd / 'reshade' / 'defaults.txt').read_text() == '1\n'
        (sd / 'reshade' / 'presets' / 'P.ini').unlink()  # the player deletes a preset: same version, it stays deleted
        code, out = run(exe, 'seed', sd, dset)
        assert out == 'seed|1|0' and not (sd / 'reshade' / 'presets' / 'P.ini').exists(), out
        write(dset / 'version.txt', '2\n')  # a new version of the set brings back only what is missing
        write(dset / 'shaders' / 'C.fx', 'c')
        code, out = run(exe, 'seed', sd, dset)
        assert out == 'seed|1|2' and (sd / 'reshade' / 'shaders' / 'C.fx').is_file(), out
        assert (sd / 'reshade' / 'shaders' / 'A.fx').read_text() == 'mine'
        code, out = run(exe, 'seed', work / 'nowhere', work / 'no_set')  # no set shipped: nothing, no error
        assert out == 'seed|1|0' and not (work / 'nowhere').exists(), out
        code, out = run(exe, 'scan', sd)
        assert out == 'preset|P\nshaders|3\ntextures|1', out

        # A bundle with shaders but no presets stages the shaders and is not an error.
        data2 = work / 'data2'
        data2.mkdir()
        bundle(work / 'drop2', presets=False)
        code, out = run(exe, 'stage', data2, work / 'drop2')
        assert code == 0 and out == 'OK|0', out
        assert (data2 / 'reshade' / 'shaders' / 'Fake.fx').is_file()

        # A folder with no reshade files at all (a textures-only pack) is fine and copies nothing.
        data3 = work / 'data3'
        data3.mkdir()
        write(work / 'plain' / 'textures' / 'a.png', b'x')
        code, out = run(exe, 'stage', data3, work / 'plain')
        assert code == 0 and out == 'OK|0', out
        assert not (data3 / 'reshade').exists()

        # More than 4096 files is refused with a plain reason and nothing is copied.
        data4 = work / 'data4'
        data4.mkdir()
        big = bundle(work / 'big', presets=False)
        for i in range(4100):
            write(big / 'reshade-shaders' / 'Shaders' / ('s%d.fx' % i), 'x')
        code, out = run(exe, 'stage', data4, big)
        assert code == 1 and 'too big' in out, out
        assert not (data4 / 'reshade' / 'shaders').exists()

    print('ok')


if __name__ == '__main__':
    main()
