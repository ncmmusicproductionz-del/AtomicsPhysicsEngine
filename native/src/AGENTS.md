## Rules we hold to

- No hitching: what takes long is spread over frames or done beside them.
- Work is only left out where nobody can see the difference.
- Every litre of ground and water is accounted for; the checks weigh it.
- Checks: `AtomicsEngine.exe --beach-shot <name>` writes `docs/<name>.txt` and pictures. The names are in `runTests` in `main.cpp`. Run one at a time.

### Mandatory 4-Platform Parity Rule

Every change touching `platform/` or `platform/platform_api.hpp` MUST be applied across ALL FOUR targets in the same edit session:
1. `platform/win32/` (Windows `x64`, MSVC)
2. `platform/linux/` (Linux `x64`, GCC)
3. `platform/macos/` (macOS `arm64`, Apple Clang)
4. `platform/android/` (Android `arm64-v8a`, NDK Clang)

Rules:
- Never add default/empty fallback methods to `platform/platform_api.hpp` to bypass implementing a platform.
- Never leave `TODO`, `stub`, or `#if 0` placeholders in any of the four platform directories.
- If a feature is genuinely OS-specific (for example Winsock `WSAStartup`), still inspect and update the corresponding lifecycle hook in the other three modules and note why each is a deliberate no-op in `platform/<os>/PARITY.md`.
- Do not report a task complete until `scripts/check_platform_parity.sh` exits `0`.
- If possible, stylize GitHub commit IDs to match the subject of commit (for example, if commit is related to road mechanics, make commit ID look like word "roads": ´r00ad5s´)

### Procedural 3D Props Contract (Zero Mesh Files)

1. Pipeline:
   - Never create or load `.glb`, `.gltf`, `.obj`, `.stl`, or Three.js/Node bake scripts.
   - Author each prop as pure runtime code in one of two targets:
     - **Triangle mesh:** `src/props/<prop>.hpp` / `.cpp` returning indexed `MeshData` (`positions`, `normals`, `uvs`, `indices`, `materialIds`) built on startup for upload to GPU vertex/index buffers.
     - **GLSL SDF:** `shaders/props/<prop>.glsl` exposing `vec2 sd_<prop>(vec3 p)` returning `(signedDistance, materialId)` for fragment-shader raymarching.

2. Coordinate Space, Scale & Winding:
   - Right-handed, Y-up, `1 unit = 1 meter`, front faces `+Z`.
   - Pivot at bottom-center `(0, 0, 0)` resting flush on `y = 0`.
   - For triangle meshes: counter-clockwise (`CCW`) outward triangle winding; compute smooth or faceted normals only after verifying outward winding (never mirror parts via negative scale—flip vertex positions and swap triangle index order instead).
   - For GLSL SDFs: keep distance bounds Lipschitz-safe (`|grad f| <= 1`) when combining smooth unions, twists, or non-uniform bends by dividing the result by the local Lipschitz factor.

3. UVs, Attributes & Materials:
   - For triangle meshes: emit indexed triangles only, real-world-meter `uv` coordinates (`1 UV unit = 1 m`; cylindrical on tubes/lathes, box-projected on extruded parts), and a per-vertex or per-submesh integer `materialId`.
   - For GLSL SDFs: return an integer-valued float `materialId` alongside distance so the fragment shader handles surface shading, procedural noise, and normals via finite differences or tetrahedron gradient.
   - Never hard-code final lighting inside prop builders; surface shading belongs in the engine's GLSL shaders.

Build `<prop>` as pure runtime code following the Procedural 3D Props Contract in AGENTS.md (zero mesh files on disk).
Target: <C++ MeshData builder | GLSL SDF>.

Before finishing, compile and run a small headless check and print:
1. Bounding box min/max (confirm `min.y` is within `0.001` of `0`).
2. For C++ meshes: vertex count, triangle count, confirmation that every vertex has finite `position`, unit-length `normal` (`|len - 1| < 0.001`), and `uv`, plus signed volume per closed sub-mesh (fix winding if negative).
3. For GLSL SDFs: sample a 3D grid around the bounding box to confirm `sd_<prop>(0, 0, 0)` is near `0`, distances are positive outside the shell, and estimated gradient magnitude stays `<= 1.05` across sampled points.
4. List of `materialId` values emitted.
Fix any failure and re-run the check before stopping.