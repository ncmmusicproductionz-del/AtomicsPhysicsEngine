"""Turns the Vulkan shaders into DirectX 12 ones: GLSL -> GLSL without addresses -> SPIR-V -> HLSL -> DXIL, and puts them in one file.

The shaders reach every buffer by its address on the card, which HLSL does not know. Here an address becomes a place in a table of
buffers: pc.g.U[k].d[i] turns into v4_[pc.g.U[k].x].d[i]. The place of the address in Globals (8 bytes) then holds the place in the
table. native/beach/dx12.cpp is the other half of this: it hands out those numbers as addresses.
Called by native/build.bat. Only what has changed is made anew.
Usage: python translate.py OBJ    writes OBJ/dxil.pack and OBJ/shader_names.inc; needs VULKAN_SDK
"""
import concurrent.futures as cf, glob, hashlib, os, re, struct, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, '..', '..', 'native', 'engine', 'shaders')
BIN = os.path.join(os.environ['VULKAN_SDK'], 'Bin')
KINDS = {'V4': 'v4_', 'U1': 'u1_', 'Store': 'store_'}

common = open(os.path.join(SRC, 'common.glsl'), encoding='utf-8').read()
bare = re.sub(r'//[^\n]*', '', common)
kind = {}
for k, names in re.findall(r'\b(V4|U1|Store)\s+([A-Z][\w\[\], ]*);', bare):
    for n in names.split(','): kind[re.match(r'\s*(\w+)', n)[1]] = k


def start_of(s, end):
    """where the expression that ends at `end` begins: names, dots, indices"""
    i = end
    while i > 0:
        c = s[i - 1]
        if c == ']' or c == ')':
            depth, o = 0, {']': '[', ')': '('}[c]
            while True:
                i -= 1
                depth += (s[i] == c) - (s[i] == o)
                if not depth: break
        elif c.isalnum() or c in '_.': i -= 1
        else: break
    return i


def change(name, s):
    local = dict((v, k) for k, vs in re.findall(r'\b(V4|U1|Store)\s+([A-Za-z_]\w*)(?=\s*(?:=|,|\)))', s) for v in [vs])
    if name == 'body.comp': local['O'] = 'V4'
    if name == 'common.glsl':
        s = re.sub(r'#extension GL_EXT_buffer_reference[^\n]*\n', '', s)
        s = re.sub(r'layout\(buffer_reference, scalar\) buffer (V4|U1) \{ (\w+) d\[\]; \};',
                   lambda m: f'#define {m[1]} uvec2\nlayout(set = {1 if m[1] == "V4" else 2}, binding = 0, scalar) buffer {m[1]}_ {{ {m[2]} d[]; }} {KINDS[m[1]]}[512];', s)
        s = re.sub(r'layout\(buffer_reference, scalar, buffer_reference_align = 8\) buffer Pairs \{ uvec2 d\[\]; \};',
                   'layout(set = 3, binding = 0, scalar) buffer Pairs_ { uvec2 d[]; } pairs_[512];', s)
        s = s.replace('layout(buffer_reference, scalar) buffer Gear {', '#define Gear uvec2\nlayout(set = 7, binding = 0, scalar) buffer Gear_ {')
        s = s.replace('layout(buffer_reference, scalar) buffer Store {', '#define Store uvec2\nlayout(set = 4, binding = 0, scalar) buffer Store_ {')
        s = re.sub(r'(buffer Gear_ \{.*?\n\});', r'\1 gear_[512];', s, count=1, flags=re.S)
        s = re.sub(r'(buffer Store_ \{.*?\n\});', r'\1 store_[512];', s, count=1, flags=re.S)
        s = s.replace('layout(buffer_reference, scalar) buffer Globals {', '#define Planet uvec2\nlayout(set = 5, binding = 0, scalar) buffer Globals_ {')
        s = re.sub(r'(buffer Globals_ \{.*?\n\});', r'\1 g_;', s, count=1, flags=re.S)
        s = re.sub(r'\n  Globals g;', '\n  uvec2 at;', s)
        s = re.sub(r'buffer_reference[^;]*Planet;', '', s)
        s = re.sub(r'(?m)^layout\(buffer_reference[^\n]*\) buffer Planet;\n', '', s)
    if name == 'planet.glsl':
        s = s.replace('layout(buffer_reference, scalar) buffer Planet {', '#undef Planet\nlayout(set = 6, binding = 0, scalar) buffer Planet_ {')
        s = re.sub(r'(buffer Planet_ \{.*?\n\});', r'\1 pln_[512];', s, count=1, flags=re.S)
    s = s.replace('pc.g.PLN.', 'pln_[g_.PLN.x].').replace('pc.g.GEAR.', 'gear_[g_.GEAR.x].')
    s = re.sub(r'#define PL pc\.g\.PLN\b', '#define PL pln_[g_.PLN.x]', s)
    s = re.sub(r'(?m)^Pairs blockStore\(\)[^\n]*\n', '', s).replace('blockStore().d[', 'pairs_[g_.INST.x].d[')
    # DirectX wants more of a shader that promises to move depth one way only
    s = re.sub(r'(?m)^layout\(depth_less\) out float gl_FragDepth;[^\n]*\n', '', s)
    s = re.sub(r'\bPairs\(pc\.g\.(\w+)\)\.d\[', r'pairs_[g_.\1.x].d[', s)
    # from the back, so that an index that itself reads a buffer is still there to be found
    at = len(s)
    while True:
        at = max(s.rfind('.d[', 0, at), s.rfind('.n,', 0, at), s.rfind('.n;', 0, at), s.rfind('.n)', 0, at))
        if at < 0: break
        i = start_of(s, at)
        e = s[i:at]
        m = re.match(r'pc\.g\.(\w+)', e)
        k = kind.get(m[1]) if m else local.get(e)
        if k and (s[at + 1] == 'd' or k == 'Store'): s = s[:i] + KINDS[k] + '[' + e + '.x]' + s[at:]
    return s.replace('pc.g.', 'g_.')


def run(*a):
    r = subprocess.run(a, capture_output=True, text=True, errors='replace')
    return '' if r.returncode == 0 else (r.stderr + r.stdout).strip() or 'failed'


# fragment shaders that are also made for an eye under water (constant 1 of the Vulkan ones); Beach::makePipelines
UNDER = ('sky.frag', 'part.frag', 'rain.frag', 'fx.frag', 'flame.frag', 'body.frag', 'surface.frag', 'road.frag')


def position_first(p):
    """A fragment shader may read fewer values than its vertex shader writes, but each has to be at the same place in both. So what
    stands last in both goes to the front."""
    s = open(p).read()
    if p.endswith('.frag.hlsl') and ': SV_Position' not in s:  # it has no use for it, and still has to leave the place free
        s = re.sub(r'(struct SPIRV_Cross_Input\s*\{\n(?:(?!\};).*\n)*)', r'\1    float4 gl_FragCoord : SV_Position;\n', s)
    s = re.sub(r'(struct SPIRV_Cross_(?:Output|Input)\s*\{\n)((?:(?!\};).*\n)*?)([^\n]*: SV_Position;\n)', r'\1\3\2', s)
    open(p, 'w').write(s)


def constant(p):
    """Globals and Planet are read thousands of times and never written: as constant buffers the card keeps them close by."""
    s = open(p).read()
    head = ''
    for space, reg, n in ((5, 2, 'glo'), (6, 3, 'pla')):
        m = re.search(r'RWByteAddressBuffer (\w+)(\[512\])? : register\(u0, space%d\);\n' % space, s)
        if not m: continue
        s = s.replace(m[0], '')
        head += (f'cbuffer {n}_ : register(b{reg}) {{ uint4 {n}4_[1024]; }};\n'
                 f'uint {n}1(uint a) {{ return {n}4_[a >> 4][a >> 2 & 3]; }}\n'
                 f'uint2 {n}2(uint a) {{ return uint2({n}1(a), {n}1(a + 4)); }}\n'
                 f'uint3 {n}3(uint a) {{ return uint3({n}1(a), {n}1(a + 4), {n}1(a + 8)); }}\n'
                 f'uint4 {n}4(uint a) {{ return uint4({n}1(a), {n}1(a + 4), {n}1(a + 8), {n}1(a + 12)); }}\n')
        for t, k in (('float', 'f'), ('int', 'i')):  # shader model 6.4 reads the types themselves
            head += ''.join(f'{t}{w.strip("1")} {n}{k}{w}(uint a) {{ return as{t}({n}{w}(a)); }}\n' for w in '1234')
        out, at = [], 0
        for k in re.finditer(r'\b%s(?=[.\[])' % m[1], s):
            if k.start() < at: continue
            e = k.end()
            if s[e] == '[':  # which buffer it is, is known without looking
                d = 0
                while True:
                    d += (s[e] == '[') - (s[e] == ']')
                    e += 1
                    if not d: break
            l = re.match(r'\.Load(?:<(uint|int|float))?([234]?)>?\(', s[e:e + 16])
            if not l: raise RuntimeError(f'{p} writes into {n}')
            out += [s[at:k.start()], n + {'float': 'f', 'int': 'i'}.get(l[1], '') + (l[2] or '1') + '(']
            at = e + l.end()
        s = ''.join(out) + s[at:]
    i = re.search(r'^(RWByteAddressBuffer|cbuffer|static|struct|Texture2D|RWTexture2D)', s, re.M).start()
    open(p, 'w').write(s[:i] + head + s[i:])


def keep_loops(p):
    """the driver unrolls what it can. In the program that moves the bodies, loops lie in loops: NVIDIA's compiler was still at it
    after five minutes, and the game did not start. With every loop kept as one it takes twelve seconds"""
    s = re.sub(r'(?m)^(\s*)(for \(|do$)', r'\1[loop] \2', open(p).read())
    open(p, 'w').write(re.sub(r'\[(?:loop|unroll)\]\s*\n\s*\[loop\]', '[loop]', s))


def one(f, out):
    stage = {'.comp': 'cs', '.vert': 'vs', '.frag': 'ps'}[os.path.splitext(f)[1]]
    p = os.path.join(out, f)
    model = '64' if f == 'surfcoarse.vert' else '60'  # it says where two pixels share a colour
    text = subprocess.run([os.path.join(BIN, 'glslc.exe'), '--target-env=vulkan1.3', '-E', '-I', out, p], capture_output=True).stdout
    mark = hashlib.sha256(text + ME).hexdigest()
    try:
        if open(p + '.mark').read() == mark: return f, '', ''
    except OSError: pass
    todo = [
        ('glsl', ['glslc', '--target-env=vulkan1.3', '-O', '-I', out, p, '-o', p + '.spv']),
        ('hlsl', ['spirv-cross', p + '.spv', '--hlsl', '--shader-model', model, '--flip-vert-y', '--hlsl-support-nonzero-basevertex-baseinstance',
                  '--hlsl-basevertex-baseinstance-binding', '1', '0', '--output', p + '.hlsl'])]
    for u in ('', '_u')[:1 + (f in UNDER)]:
        todo.append(('dxil' + u, ['dxc', '-nologo', '-T', f'{stage}_{model[0]}_{model[1]}', '-E', 'main', '-Wno-everything', '-Qstrip_debug', '-Qstrip_reflect']
                     + (['-D', 'SPIRV_CROSS_CONSTANT_ID_1=true'] if u else []) + [p + '.hlsl', '-Fo', p + u + '.dxil']))
    for what, cmd in todo:
        e = run(os.path.join(BIN, cmd[0] + '.exe'), *cmd[1:])
        if e: return f, what, e
        if what == 'hlsl':
            position_first(p + '.hlsl')
            constant(p + '.hlsl')
            if f == 'body.comp': keep_loops(p + '.hlsl')
    open(p + '.mark', 'w').write(mark)
    return f, '', ''


def write(path, data):
    """only when it differs, so that nothing is compiled for nothing"""
    try:
        if open(path, 'rb').read() == data: return
    except OSError: pass
    open(path, 'wb').write(data)


def pack(names, out, to):
    """one file: how many, then for each its name (48 bytes), offset and size, then all of them. Read by dxil() in dx12.cpp"""
    head, body, at = b'', b'', 4 + 56 * len(names)
    for n in names:
        d = open(os.path.join(out, n + '.dxil'), 'rb').read()
        d += bytes(-len(d) % 4)
        head += struct.pack('48sII', n.encode(), at + len(body), len(d))
        body += d
    write(to, struct.pack('I', len(names)) + head + body)
    return 4 + len(head) + len(body)


ME = open(__file__, 'rb').read()

if __name__ == '__main__':
    obj = os.path.abspath(sys.argv[1])
    out = os.path.join(obj, 'dx12')
    os.makedirs(out, exist_ok=True)
    for f in glob.glob(os.path.join(SRC, '*')):
        n = os.path.basename(f)
        write(os.path.join(out, n), change(n, open(f, encoding='utf-8').read()).encode())
    todo = sorted(os.path.basename(f) for e in ('comp', 'vert', 'frag') for f in glob.glob(os.path.join(SRC, '*.' + e)))
    bad = 0
    with cf.ThreadPoolExecutor(max(2, (os.cpu_count() or 4) * 3 // 4)) as ex:
        for f, what, e in ex.map(lambda f: one(f, out), todo):
            bad += bool(what)
            if what: print(f'{f} {what}: ' + ' | '.join(l for l in e.splitlines() if 'error' in l.lower() or 'exception' in l)[:600])
    if bad: sys.exit(1)
    names = [f + u for f in todo for u in ('', '_u')[:1 + (f in UNDER)]]
    size = pack(names, out, os.path.join(obj, 'dxil.pack'))
    write(os.path.join(obj, 'shader_names.inc'), ''.join(f'{{ spv::{f.replace(".", "_")}, "{f}" }},\n' for f in todo).encode())
    print(f'{len(todo)} shaders for DirectX 12, {size / 1e6:.1f} MB')
