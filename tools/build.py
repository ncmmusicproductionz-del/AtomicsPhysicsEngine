"""Builds the game. native/build_fast.bat calls this after it has set up Visual Studio.

Every step remembers what it was made from (the contents of its files and its command line) and is left out when nothing of that
has changed. The steps that do not wait for each other run at the same time, at low priority, so that the PC stays usable.
Usage: python build.py [release | next | dev | check]
  release  bin/AtomicsEngine.exe, all three renderers
  next     the same as bin/AtomicsNext.exe: to test a build before Play.bat gets it (tools/test.py switch)
  dev      bin/AtomicsDev.exe, quick: Vulkan only. The DirectX 12 and OpenGL shaders stay as they were last built
  check    looks for mistakes in the shaders and the C++ of the planet and builds nothing
"""
import concurrent.futures as cf, glob, hashlib, json, msvcrt, os, re, shutil, subprocess, sys, threading, time
import uimatter
HERE = os.path.dirname(os.path.abspath(__file__))
NATIVE = os.path.normpath(os.path.join(HERE, '..', 'native'))
SHADERS = os.path.join('engine', 'shaders')
# what draws the world, once more for shader packs: without light (engine/shaders/pack.glsl)
PACK = 'surface surffar body tree prop gear gear_build gear_metal gear_beast gear_home block blockfar'.split()
SANDBOX = 'adapter atmosphere cave_gen crafting edit_store enso ephemeris geology interaction interior inventory landslides liquefaction material_physics power_grid prospect raycast recipes sandbox_file seasons sinkhole solar_system star_system surface_lod swimming tectonics trees tunnel tunnel_mesh universe vehicle volcanoes vortex_rings'.split()
PARTS = 8  # of the C++ that holds the shaders
WARN = ['/W3', '/DNDEBUG', '/DNOMINMAX', '/D_CRT_SECURE_NO_WARNINGS']
LOW = subprocess.BELOW_NORMAL_PRIORITY_CLASS
start = time.time()
said = threading.Lock()


def say(text):
    with said: print(f'{time.time() - start:6.1f} s  {text}', flush=True)


class Failed(Exception): pass


def read(path):
    try:
        with open(path, 'rb') as f: return f.read()
    except OSError: return None


def write(path, text):
    """only when it differs, so that nothing is compiled for nothing"""
    data = text.encode()
    if read(path) != data:
        with open(path, 'wb') as f: f.write(data)


sums, summing = {}, threading.Lock()


def digest(path):
    """of a file's contents, read once for each time it was written"""
    try: st = os.stat(path)
    except OSError: return 'none'
    key = (os.path.abspath(path).lower(), st.st_mtime_ns, st.st_size)
    if key not in sums:
        with open(path, 'rb') as f: d = hashlib.file_digest(f, 'sha256').hexdigest() if hasattr(hashlib, 'file_digest') else hashlib.sha256(f.read()).hexdigest()
        with summing: sums[key] = d
    return sums[key]


def mark(cmd, files): return hashlib.sha256(json.dumps([cmd, [(f, digest(f)) for f in sorted(files)]]).encode()).hexdigest()


def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True, errors='replace', creationflags=LOW)
    return r.returncode, (r.stdout + r.stderr).strip()


def step(name, out, cmd, files, listed=None, tell=True):
    """runs cmd unless `out` was made by the same command from the same files. `listed`: where the compiler writes what it included"""
    note = os.path.join('obj', 'made', name + '.json')
    try: old = json.loads(read(note) or b'{}')
    except ValueError: old = {}
    if all(os.path.exists(o) for o in out) and old.get('mark') == mark(cmd, old.get('files', files)) and (listed or old['files'] == files):
        return False
    t = time.time()
    if os.path.exists(note): os.remove(note)  # a step that is broken off must not look finished
    code, text = run(cmd)
    if code: raise Failed(f'{name}:\n{text}')
    lines = [l for l in text.splitlines() if 'warning' in l]
    if listed:
        found = json.loads(read(listed))['Data']['Includes']
        files = files + [f for f in found if 'program files' not in f.lower() and 'vulkansdk' not in f.lower()]
    write(note, json.dumps({'mark': mark(cmd, files), 'files': files}))
    if tell: say(f'{name}, {time.time() - t:.1f} s' + ''.join('\n          ' + l for l in lines))
    return True


# ---- shaders for Vulkan

def included(path, seen):
    if path in seen: return seen
    seen.append(path)
    for n in re.findall(rb'(?m)^\s*#\s*include\s+"([^"]+)"', read(path) or b''):
        included(os.path.join(SHADERS, n.decode()), seen)
    return seen


def shaders(ex):
    """obj/shaders.h names every shader and obj/shaders0.cpp and on hold them. Apart, so that a changed shader does not make the C++ of the
    planet, by far the longest file, be compiled again"""
    glslc = os.path.join(os.environ['VULKAN_SDK'], 'Bin', 'glslc.exe')
    todo = sorted(os.path.basename(f) for e in ('comp', 'vert', 'frag') for f in glob.glob(os.path.join(SHADERS, '*.' + e)))
    all_ = [(f, f, []) for f in todo] + [(f'pack_{p}.frag', p + '.frag', ['-DPACK']) for p in PACK]

    def one(a):
        name, f, more = a
        src, out = os.path.join(SHADERS, f), os.path.join('obj', name + '.inc')
        # -O0: the driver does the real optimizing when the game starts; -O here only took minutes
        cmd = [glslc, '--target-env=vulkan1.3', '-O0', *more, '-I', SHADERS, '-mfmt=c', src, '-o', out]
        try: return step(name, [out], cmd, included(src, []), tell=False), None
        except Failed as e: return False, str(e)

    done = list(ex.map(one, all_))
    bad = [e for _, e in done if e]
    if bad: raise Failed('\n'.join(bad))
    names = [a[0].replace('.', '_') for a in all_]
    write('obj/shaders.h', '#pragma once\n#include <cstdint>\n#include <span>\nnamespace spv {\n'
          'struct Shader {\n  const uint32_t* code;\n  size_t words;\n'
          '  operator std::span<const uint32_t>() const { return { code, words }; }\n'
          '  operator const uint32_t*() const { return code; }\n};\n' + ''.join(f'extern const Shader {n};\n' for n in names) + '}\n')
    # in parts that are compiled at the same time: so many numbers take the compiler long. In the namespace that app.cpp has
    for i in range(PARTS):
        write(f'obj/shaders{i}.cpp', '#include <cstdint>\n#include <iterator>\n#include <span>\nnamespace beachgame {\n#include "shaders.h"\nnamespace spv {\n' + ''.join(
            f'static constexpr uint32_t {n}_[] =\n#include "{a[0]}.inc"\n;\nconstinit const Shader {n} = {{ {n}_, std::size({n}_) }};\n'
            for n, a in list(zip(names, all_))[i::PARTS]) + '}\n}\n')
    write('obj/shader_names.inc', ''.join(f'{{ spv::{f.replace(".", "_")}, "{f}" }},\n' for f in todo))
    # what the menus are made of, as a string for the start menu (src/ui.h)
    uimatter.write('obj')
    say(f'{len(all_)} Vulkan shaders, {sum(d for d, _ in done)} of them new')


def translate(which, made):
    """the script looks at every shader by itself. When not one file is different it need not even start"""
    files = sorted(glob.glob(os.path.join(SHADERS, '*'))) + [os.path.join(HERE, d, 'translate.py') for d in ('dx12', 'opengl')]
    step(f'{which} shaders', made, [sys.executable, os.path.join(HERE, which, 'translate.py'), 'obj'], files)


# ---- C++

def compile_(name, src, flags):
    out, deps = f'obj\\{name}.obj', f'obj\\made\\{name}.deps'
    step(name + '.obj', [out], ['cl', '/nologo', '/c', *flags, '/sourceDependencies', deps, '/Fo' + out, src], [src, TOOLS], deps)


def flags():
    sdk = ['/I', os.path.join(os.environ['VULKAN_SDK'], 'Include')]
    planet = ['/arch:AVX', '/std:c++20', '/EHsc', '/bigobj', '/fp:fast', *WARN, '/DATOMICS_ENABLE_DLSS', '/I', 'obj', '/I', 'sandbox', '/I', 'dlss', *sdk]
    api = ['/O2', '/std:c++20', '/EHsc', *WARN, '/I', 'obj', *sdk]
    box = ['/O2', '/arch:AVX', '/std:c++20', '/EHsc', '/fp:fast', *WARN, '/I', 'sandbox']
    menu = ['/O2', '/Oi', '/GL', '/arch:AVX', '/fp:fast', '/std:c++17', '/EHsc', '/W3', '/wd4244', '/wd4267', '/wd4305', '/wd4996', '/DNDEBUG']
    return planet, api, box, menu


def resources():
    real = ['/dREAL_SOUNDS'] if os.path.exists('sound/real.pack') else []
    text = read('menu/menu.rc').decode()
    files = ['menu\\menu.rc'] + [os.path.normpath(os.path.join('menu', f)) for f in re.findall(r'"([^"]+)"', text)]
    step('menu.res', ['obj\\menu.res'], ['rc', '/nologo', *real, '/fo', 'obj\\menu.res', 'menu\\menu.rc'], [f for f in files if os.path.exists(f)])


def build(kind):
    planet, api, box, menu = flags()
    packs = kind != 'dev' or not (os.path.exists('obj/dxil.pack') and os.path.exists('obj/gl.pack') and os.path.exists('obj/gl_layout.inc'))
    held = [f'shaders{i}' for i in range(PARTS)]
    objs = ['main', 'glload', 'app', 'dx12', 'gl', *held, *SANDBOX]
    with cf.ThreadPoolExecutor(os.cpu_count() or 4) as ex:
        shaders(ex)
        dx, gl = (ex.submit(translate, w, m) if packs else None
                  for w, m in (('dx12', ['obj/dxil.pack']), ('opengl', ['obj/gl.pack', 'obj/gl_layout.inc'])))

        def after(waits, f, *a):
            for w in waits:
                if w: w.result()
            f(*a)
        jobs = [j for j in (dx, gl) if j]
        jobs += [ex.submit(compile_, 'app', 'engine\\app.cpp', ['/O2', *planet]),
                 ex.submit(compile_, 'main', 'src\\main.cpp', menu), ex.submit(compile_, 'glload', 'src\\glload.cpp', menu),
                 ex.submit(compile_, 'dx12', 'engine\\dx12.cpp', api)]
        jobs += [ex.submit(compile_, n, f'obj\\{n}.cpp', api) for n in held]
        jobs += [ex.submit(compile_, n, f'sandbox\\{n}.cpp', box) for n in SANDBOX]
        for j in jobs: j.exception()  # all of them come to their end, so that every mistake is told at once
        jobs += [ex.submit(after, [gl], compile_, 'gl', 'engine\\gl.cpp', api), ex.submit(after, [dx, gl], resources)]
        bad = {str(j.exception()) for j in jobs if j.exception()}
        if bad: raise Failed('\n'.join(sorted(bad)))
    exe = 'bin\\' + {'release': 'AtomicsEngine', 'next': 'AtomicsNext', 'dev': 'AtomicsDev'}[kind] + '.exe'
    made = 'obj\\made\\' + os.path.basename(exe)
    files = [f'obj\\{o}.obj' for o in objs] + ['obj\\menu.res']
    libs = 'winmm nvsdk_ngx_s advapi32 user32 shell32 ole32 d3d12 dxgi d3dcompiler delayimp'.split()
    late = ['vulkan-1.dll', 'd3d12.dll', 'dxgi.dll', 'D3DCOMPILER_47.dll']
    cmd = ['link', '/nologo', '/LTCG', '/SUBSYSTEM:WINDOWS', *files, '/OUT:' + made, '/LIBPATH:' + os.path.join(os.environ['VULKAN_SDK'], 'Lib'),
           '/LIBPATH:dlss', *('/DELAYLOAD:' + d for d in late), *(l + '.lib' for l in libs)]
    # linked beside, then copied: a build that fails leaves the game as it was
    step(os.path.basename(exe), [made], cmd, files)
    if digest(made) != digest(exe):
        try: shutil.copyfile(made, exe)
        except PermissionError: raise Failed(f'{exe} is running. Close the game first, or build it as "next".')
    beside()
    say(f'native\\{exe}')


def beside():
    """what has to lie next to the program: DLSS, the compiler for shader packs, and Microsoft's runtime, which not every PC has"""
    crt = os.path.join(os.environ['VCToolsRedistDir'], 'x64', 'Microsoft.VC143.CRT')
    for f in ['dlss\\nvngx_dlss.dll', os.path.join(os.environ['VULKAN_SDK'], 'Bin', 'shaderc_shared.dll')] + [
            os.path.join(crt, d + '.dll') for d in ('msvcp140', 'vcruntime140', 'vcruntime140_1')]:
        to = os.path.join('bin', os.path.basename(f))
        if not os.path.exists(f): raise Failed(f'{f} was not found.')
        if digest(f) != digest(to): shutil.copy2(f, to)


def check():
    with cf.ThreadPoolExecutor(os.cpu_count() or 4) as ex: shaders(ex)
    code, text = run(['cl', '/nologo', '/Zs', *flags()[0], 'engine\\app.cpp'])
    if code: raise Failed(text)
    say('No mistakes.')


if __name__ == '__main__':
    kind = sys.argv[1] if len(sys.argv) > 1 else 'release'
    if kind not in ('release', 'next', 'dev', 'check'): sys.exit(__doc__)
    if not os.environ.get('VULKAN_SDK'): sys.exit('Vulkan SDK not found.')
    if not shutil.which('cl'): sys.exit('Start native\\build_fast.bat instead: it finds Visual Studio first.')
    os.chdir(NATIVE)
    os.makedirs('obj/made', exist_ok=True)
    os.makedirs('bin', exist_ok=True)
    # a file that names the compiler: with another one everything is made again
    TOOLS = 'obj\\made\\compiler.txt'
    write(TOOLS, os.environ.get('VCToolsVersion', '') + ' ' + os.environ['VULKAN_SDK'])
    # one build at a time. Windows lets go of the lock by itself, also when a build is broken off
    lock = open('obj/build.lock', 'a+b')
    told = False
    while True:
        try:
            lock.seek(0)
            msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
            break
        except OSError:
            if not told: say('Another build is running, waiting for it.')
            told = True
            time.sleep(1)
    try: check() if kind == 'check' else build(kind)
    except Failed as e:
        lines = [l for l in str(e).splitlines() if re.search(r'error|unresolved|not found|running', l)] or str(e).splitlines()[-20:]
        print('\n'.join(dict.fromkeys(l[:300] for l in lines[:40])))
        sys.exit('The build failed.')
