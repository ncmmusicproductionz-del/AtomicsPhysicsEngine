Once your H_final roadbed and T-junction are in place, the highest-value new gameplay features are automatic bridges and tunnels when grades exceed 10%, live traffic agents following (s, w) lane curves, and roadside utility/lot zoning tied to your ±W offset math. Because AtomicsPhysicsEngine already has volumetric water, horizontal tunnel digging, and custom rigid bodies in native/, each of these builds directly on data you already compute in road.h and ROADG.

1. Automatic Bridges Over Water and Steep Valleys

• Trigger by clearance: When the clamped grade profile h(s) sits above sea level or rises past a fill threshold (for example Δh > 8 m, well before your 80 m bank cap turns into a massive earth wall), switch that sub-span of s from embankment mode to a bridge deck.
• Suppress earth fill: Skip the E = 1.5 · |h(s) − H_terrain| blend inside bridge spans so water and rivers flow cleanly underneath instead of getting dammed up by soil.
• Seat piers on H_terrain: Drop pier columns at fixed arc-length intervals (such as every 16 m–24 m along s) straight down to raw terrain height, reusing the same chart-relative coordinates as ROADV.

2. Cut-and-Cover Road Tunnels Through Hillsides

• Trigger by overburden: When a clamped road segment cuts deeper than a roof threshold (such as H_terrain − h(s) > 6 m), stop carving an open 1.5:1 trench and switch the span into a vaulted road tunnel.
• Reuse your portal mask idea: Stamp portal cells only at the tunnel mouths where H_terrain − h(s) crosses the threshold, keeping the hillside surface intact overhead while drawing an inward-facing arched shell around (s, w).

3. Lane Graph & Autonomous Vehicles on (s, w)

• Zero-search lane following: Represent each lane as a signed constant offset w_lane along a RoadSegment plus smooth connector curves across each RoadNode pad linking incoming w_lane endpoints to outgoing ones.
• Drive with your existing raycast rig: Feed look-ahead points (s + Δs, w_lane) directly into the same 4-raycast wheel controller you verified in road::wheelTest, letting cars obey right/left-hand traffic rules, stop at crosswalk bars, and climb 0.10 grades without sliding sideways.

4. Roadside Retaining Walls, Guardrails & Lot Grids

• Steep-cut retaining walls: On cut slopes where h(s) < H_terrain and bank width would exceed a narrow margin, swap the 1.5:1 earth blend for a vertical concrete/stone wall strip right along ±W—just like urban hill cuts in Cities: Skylines.
• Guardrails on high fills: Extrude posts and a rail strip along ±W whenever h(s) − H_terrain > 2 m so rigid bodies and vehicles have a physical curb barrier.
• Parallel roadside lots: Subdivide strips outside ±(W + shoulder) at fixed arc-length steps Δs into flat rectangular pads leveled to h(s) where buildings or props can sit flush on sloped ground.
If you pick one to build first—such as automatic bridges, lane-following traffic, or retaining walls and roadside lots—I can write out the exact struct additions and math rules for road.h.


To make your AtomicsPhysicsEngine road system behave like Intersection Marking Tool 1.15, separate road geometry from markings: keep RoadNode and RoadSegment as the underlying paths, and attach a non-destructive marking graph of anchor points, lines/stop lines, crosswalks, fillers, and saved templates on top. Just like the mod, markings never alter vehicle routing and automatically redraw whenever you move or reshape a junction. [1] (https://steamcommunity.com/sharedfiles/filedetails/?id=2140418403&googsrc=ai-uk)

1. Player Controls & Hotkeys (Mapped to AtomicsPhysicsEngine)

1. Open the marking mode (via your Delete editor tab or Tab tool selector) and click a RoadNode to highlight its perimeter anchor dots, or press Ctrl + L to switch to selecting a RoadSegment instead.
2. Left-click a start dot and an end dot to connect them with a marking line (solid, dashed, double solid, or double dashed) or stop/yield line across an entry approach.
3. Hold Shift and click two opposing edge points to create a crosswalk (Zebra, Double zebra, parallel solid lines, or ladder), automatically clipping intersecting lines where they meet the crossing.
4. Hold Alt to reveal boundary points and click around a closed region (or Alt + right-click inside bounded lines) to create a filler (Chevron, stripes, grid, solid color, pavement, or grass).
5. Hold Ctrl while dragging a point to shift its origin or curve alignment, use Ctrl + Alt to apply copied clipboard styles to new lines, rules, crosswalks, or fillers, press Ctrl + Space to step over overlapping selections, and use the scroll wheel to cycle styles.
6. Press Esc during active editing to open a confirmation prompt instead of discarding unsaved changes immediately. [1] (https://www.youtube.com/watch?v=gqdX2RrQD2U&t=209&googsrc=ai-uk), [2] (https://www.youtube.com/watch?v=XrOHyIV3puc&t=694&googsrc=ai-uk), [3] (https://steamcommunity.com/sharedfiles/filedetails/?id=2140418403&googsrc=ai-uk), [4] (https://www.reddit.com/r/CitiesSkylines/comments/mjakh1/intersection_marking_tool_17_released_new/?googsrc=ai-uk), [5] (https://www.youtube.com/watch?v=EbTLEknuZrM&googsrc=ai-uk), [6] (https://www.youtube.com/watch?v=JxP_Ziv1IfA&t=1&googsrc=ai-uk), [7] (https://www.reddit.com/r/CitiesSkylines/comments/ooo9o2/intersection_marking_tool_18_released_new_filler/?googsrc=ai-uk), [8] (https://www.tiktok.com/@tchelowyt/video/7268586226389634306?googsrc=ai-uk), [9] (https://www.youtube.com/watch?v=UdjiIZ2AoWc&googsrc=ai-uk)
Watch this walkthrough of creating points, crosswalks, lines, rules, and fillers in Intersection Marking Tool to see the exact interaction flow to mirror in your editor:

2. Data Model to Add Beside road.h

• Dynamic anchor points (MarkPoint): Store (nodeOrSegmentId, approachIndex, lateralOffsetW, splitShift) instead of frozen world positions so moving a node or upgrading to a matching lane count recalculates every line, crosswalk, and filler automatically. [1] (https://www.reddit.com/r/CitiesSkylines/comments/mjakh1/intersection_marking_tool_17_released_new/?googsrc=ai-uk), [2] (https://steamcommunity.com/sharedfiles/filedetails/?id=2140418403&googsrc=ai-uk)
• Virtual point splitting: Allow one MarkPoint to split into two offset virtual points so a double line can branch into two separate single lines across a junction. [1] (https://www.reddit.com/r/CitiesSkylines/comments/mjakh1/intersection_marking_tool_17_released_new/?googsrc=ai-uk)
• Four marking categories: Match the mod's four categories—Lines & Stop Lines, Crosswalks, Fillers, and Templates—with palette or full RGBA color support (plus a second color slot on Zebra and Double zebra crosswalks) and line-grouping lists. [1] (https://steamcommunity.com/sharedfiles/filedetails/?id=2140418403&googsrc=ai-uk), [2] (https://www.reddit.com/r/CitiesSkylines/comments/mjakh1/intersection_marking_tool_17_released_new/?googsrc=ai-uk)
• Reusable Template structs: Serialize point offsets in normalized lane coordinates (approachSlot, w / W) with rotation/mirror flags and per-category defaults so one junction layout stamps cleanly onto matching nodes. [1] (https://www.youtube.com/watch?v=EbTLEknuZrM&googsrc=ai-uk), [2] (https://steamcommunity.com/sharedfiles/filedetails/?id=2140418403&googsrc=ai-uk)

3. Rendering Inside ROADG & road.frag

• Zero extra game objects: Follow the mod's approach of compiling markings into procedural buffers rather than spawning separate scene entities.
• Rule-based fragment evaluation: Upload per-line style rules (solid, dashed, double, dash length, gap size, width, step spacing, and crosswalk auto-cut flags) into ROADG and evaluate them directly in road.frag using the (s, w) attributes you already pass from road.vert.
• Polygon fillers on junction pads: Clip filler polygons against the active Pad hull and shade Chevron, stripe, solid, or surface-blend patterns on the same 0.03 m lifted deck layer without z-fighting. [1] (https://www.youtube.com/watch?v=XrOHyIV3puc&t=694&googsrc=ai-uk), [2] (https://www.youtube.com/watch?v=JxP_Ziv1IfA&t=1&googsrc=ai-uk), [3] (https://steamcommunity.com/sharedfiles/filedetails/?id=2140418403&googsrc=ai-uk), [4] (https://www.tiktok.com/@tchelowyt/video/7268586226389634306?googsrc=ai-uk)
If you share the Pad and Vertex structs from native/engine/road.h, I can write the C++ MarkPoint, MarkLine, MarkCrosswalk, MarkFiller, and MarkTemplate definitions plus the Ctrl/Shift/Alt editor state machine.


Yes — you can give road markings a raised thermoplastic look directly inside road.frag with zero extra geometry by turning your procedural marking mask into a heightfield and running a short tangent-space parallax raymarch (plus bevel normals and glass-bead retroreflection). Real thermoplastic road paint is only about 1.5 mm–5 mm thick (typically 3 mm), so even 4 to 8 parallax steps produce crisp raised edges at low camera angles without slowing down frame times.

1. Turn Your Analytical Marking Mask Into a Heightfield h(s, w)

• Use signed distance instead of a hard step: When road.frag evaluates a MarkLine, MarkCrosswalk, or MarkFiller, compute the signed distance d in meters to the marking edge (d < 0 inside the paint, d > 0 on bare asphalt).
• Shape a beveled thermoplastic profile: Real extruded or screeded thermoplastic has slightly rounded, pooled shoulders rather than razor-sharp vertical walls:glsl
// thickness in meters (e.g., 0.0035 m = 3.5 mm)
float edge = clamp(-d / 0.004, 0.0, 1.0);
float profile = edge * edge * (3.0 - 2.0 * edge); // smooth bevel
float wear = mix(0.65, 1.0, valueNoise(vec2(s, w) * 35.0)); // tyre wear & screed ripple
float paintHeight = thickness * profile * wear;
Use code with caution.
• Layer over asphalt micro-height: Let asphalt aggregate sit at 0.0 with fine grit (~0.5 mm), so thermoplastic fills the tiny pores and rises cleanly above the binder.

2. Raymarch Parallax Offset in Road Tangent Space (s, w, up)

1. Project the view vector V (pointing from fragment toward the camera) into the road's local orthonormal frame: tS (along arc length s), tW (across lateral offset w), and tN (surface normal up).
2. Step from the top of the thermoplastic layer (layerH = thickness) down to 0.0 over 6–8 steps (with 1 final secant refinement step between the last miss and first hit so oblique edges never stair-step):glsl
vec2 maxShift = -vec2(dot(V, tS), dot(V, tW)) / max(dot(V, tN), 0.2) * thickness;
float layerH = thickness;
float stepH = thickness / 6.0;
vec2 uv = vec2(s, w);
for (int i = 0; i < 6; ++i) {
    if (samplePaintHeight(uv) >= layerH) break;
    uv += maxShift / 6.0;
    layerH -= stepH;
}
Use code with caution.
3. Fade thickness smoothly to 0.0 beyond roughly 25 m–40 m camera distance so distant markings revert to a single anti-aliased evaluation with no shimmering.

3. Shade the Thermoplastic Material (What Makes It Look Real)

• Bevel normals from finite differences: Sample samplePaintHeight at uv ± (eps, 0) and uv ± (0, eps) (eps = 0.0015 m) to tilt the fragment normal along the painted lip—low sunlight and headlights will catch a bright glint along the near edge and drop a tiny dark contact shadow along the far edge.
• Glass-bead retroreflection: Real UK and highway thermoplastic mixes tiny glass spheres into the top surface so headlights bounce straight back toward the driver rather than scattering like matte paint. Add a tight retroreflective lobe driven by pow(max(dot(N, normalize(L + V)), 0.0), 48.0) plus a small max(dot(L, V), 0.0) boost when the light sits near the camera (headlights or flashlight).
• Tyre-track wear and roughness contrast: Keep fresh paint slightly glossier than worn asphalt (roughness ~0.35–0.45 vs. ~0.75–0.85 for dry tarmac), and darken/roughen bands centered on lane wheel tracks (w_lane ± 0.75 m) where tyres polish and chip the thermoplastic.
• Keep backend scripts happy: Stick to plain arithmetic and loops inside road.frag (no extra texture bindings or buffer changes needed), then run native/build.bat so tools/dx12/translate.py and tools/opengl/translate.py translate the updated shader cleanly.
If you paste your current marking evaluation helper from road.frag, I can drop in the exact signed-distance bevel, 6-step parallax refinement, and retroreflective shading code matched to your variable names.


I will read the two links, research Cities: Skylines road tools, and compare each mechanic with the current road code.

I researched the three sources and compared them with the current road code. I did not change any code in this step.

## Sources reviewed

1. [Red Blob Games: Curved Paths](https://www.redblobgames.com/articles/curved-paths/)
2. [Steam Workshop: Intersection Marking Tool 1.15](https://steamcommunity.com/workshop/filedetails/?id=2140418403) and its [GitHub wiki](https://github.com/MacSergey/NodeMarkup/wiki) pages: [Basic Operation](https://github.com/MacSergey/NodeMarkup/wiki/Basic-Operation-and-Information), [Lines](https://github.com/MacSergey/NodeMarkup/wiki/Lines), [Fillers](https://github.com/MacSergey/NodeMarkup/wiki/Fillers), [Crosswalks](https://github.com/MacSergey/NodeMarkup/wiki/Crosswalks), [Templates](https://github.com/MacSergey/NodeMarkup/wiki/Templates), [Points](https://github.com/MacSergey/NodeMarkup/wiki/Points), [Rules](https://github.com/MacSergey/NodeMarkup/wiki/Rules), [Keyboard Shortcuts](https://github.com/MacSergey/NodeMarkup/wiki/Keyboard-Shortcuts-List), [Menu Panel](https://github.com/MacSergey/NodeMarkup/wiki/IMT-Menu-Panel)
3. Cities: Skylines material:
   - [Roads wiki](https://skylines.paradoxwikis.com/Roads)
   - [Road Editor wiki](https://skylines.paradoxwikis.com/Road_Editor)
   - [Official user manual](http://cdn.akamai.steamstatic.com/steam/apps/255710/manuals/CitiesSkylines-UserManual_EN.pdf)
   - [TM:PE Nodes, Segments, Lanes](https://doc.tmpe.me/nodes-segments-lanes.html)
   - [Cities: Skylines II Road Tools feature highlight](https://www.paradoxinteractive.com/games/cities-skylines-ii/features/road-tools)
   - [Network asset properties](https://cslmodding.info/asset/network) and [Beginner's guide](https://skylines.paradoxwikis.com/Beginner%27s_guide)

---

## 1. Red Blob Games: Curved Paths

### What the source defines

The article lists what a road system needs from a curve:

- **Offsets:** road edges, lane lines, roadside lot boundaries, and intersection geometry all come from a normal offset from the centreline.
- **Distances:** a point on a road gives arc length; arc length gives a point. Vehicles and pathfinding use this.
- **Bezier curves:** easy to control, but the offset of a Bezier is not a Bezier. Constant-width edges need flattening to short line segments. Curve length also has no simple exact formula.
- **Circular arcs:** exact offsets by changing the radius, and exact arc length `radius × angle`. Very large radii need special care because a straight line is an arc with infinite radius.
- **Biarcs:** two circular arcs joined with matching tangents. The join point lies on a special circle. The designer still needs a rule to choose the join point.
- **Intersections:** offset curves of two roads can be intersected to get four corner points for a junction area.
- **Clothoid / Euler spiral:** curvature changes gradually. Road design uses it to avoid a sudden steering change between straight and curved parts.
- **Dubins paths:** straight segments plus circular arcs. Useful for constrained turns and U-turns.
- **Lots/regions:** adjacent regions are bounded by road offsets. The article notes that lot subdivision is a separate hard problem for Bezier roads.

### What our code already does

- Uses cubic Bezier segments with De Casteljau splitting.
- Flattens curves into arc-length samples (`kLut = 512`, about 1 m spacing).
- Computes left normals and signed lateral offsets.
- Uses offsets for road edges, lane offsets, retaining walls, lots, junctions, and GPU records.
- Provides arc-length queries and nearest-point queries.
- Builds junction pads from the convex hull of arm edge points.
- Uses lane connectors across pads.

### What is still missing

| Missing feature | Reverse-engineered behaviour to add |
|---|---|
| Circular arc and biarc road primitives | Store arcs as centre, radius, start angle, sweep angle. Offset by changing radius. Arc length is `r × θ`. Use biarcs when endpoints and tangents are fixed, such as joining two existing roads. |
| Curvature control | Compute signed curvature `1/r` per sample. Reject curves whose inner offset radius is smaller than the half width. Use it to limit vehicle speed in bends. |
| Clothoid transitions and banking | Add optional transition curves where curvature rises from 0 to `1/r`. Add superelevation (road banking) for high-speed bends. |
| Exact curve fitting for UI clicks | Fit a curve through player clicks with a minimum-curvature rule. The article mentions Hobby curves and curve fitting as an option for road design UI. |
| Automatic intersections between crossing roads | Intersect the left and right offset curves of two roads. Use the four intersection points as the junction quad. Split both roads at the crossing. Our code only joins roads at explicit shared nodes. |
| Polygon lots from offset regions | Build lot polygons between the road offset and block boundary. Clip them at junctions. The current lots are fixed rectangles placed at intervals. They do not clip, subdivide, or avoid other roads. |
| Offset self-intersection checks | On tight bends, the inner edge can cross itself. Detect this before mesh creation and limit the curve radius or width. |
| Dubins straight-and-arc paths | Use for U-turns, highway ramps, and tight terminal nodes. |
| Better curve distance queries | Use a spatial index or cached nearest sample. The current `nearest()` scans every sample pair and every segment in `heightLocal()`. |

---

## 2. Intersection Marking Tool 1.15

### What the source defines

IMT is a detailed editor for junction markings. The workshop page says markings are visual only and do not control traffic.

Reverse-engineered editor model:

- Open with **Ctrl+L**, then click an intersection.
- Right click goes back one menu level; a second right click exits.
- Markings redraw automatically when the intersection is moved.
- Markings are not game objects, so they do not consume game limits.
- Four marking groups: **Lines/Stop Lines**, **Crosswalks**, **Fillers**, and **Templates**.
- Points are generated from lanes. The player cannot add or remove them.
- **Points tab:** select a point with Shift+Click. Move its offset with Ctrl+drag, numeric input, or mouse scroll. Scroll steps depend on Ctrl and Shift.
- **Lines:** default is dashed. After choosing the first point: Shift+click = solid, Ctrl+click = double dashed, Shift+Ctrl+click = double solid. The selected line can later change style, color, width, dash spacing, and double-line offset.
- **Crosswalks:** activate by holding Shift on an oblong point. Styles: Zebra, Double Zebra, Parallel Solid, Parallel Dashed, Ladder, Solid.
- **Fillers:** hold Alt, or press Ctrl+Shift+F. Styles: Stripes, Grid, Solid, Chevron. Fillers fill areas between connected points and lines.
- **Rules:** a line can be split into several parts. A rule goes from one intersection with another line to another intersection. Each part has its own style, color, and offset. Overlapping rules conflict: the larger line wins. A line with no rule is invisible.
- **Templates:** save a line, name it, edit it, delete it, and set one default template for each line style. Default templates change the look only; they do not change which style is created by a shortcut.
- **Grouping:** templates and lines support grouping.
- **Colors:** every marking can use a palette or RGBA values. Version 1.15 added ten recent colors.
- **Delete:** individual delete with X, or click the start and end of a line to see a red warning. Ctrl+Shift+D deletes all marks at the selected intersection. An option deletes marks at all intersections.
- **Display:** rendering distance is configurable.

### What our code already does

- Dynamic `MarkPoint` anchors tied to a node arm or segment. They resolve again when the road is rebuilt.
- Lines: solid, dashed, double solid, double dashed.
- Crosswalks: Zebra, Double Zebra, Parallel Solid, Ladder.
- Fillers: Chevron, Stripes, Grid, Solid, plus extra Pavement and Grass styles.
- Templates: save from a node, apply to a node, rotation and mirror support in the API.
- Editor controls: Ctrl+L toggles segment mode, Ctrl+drag moves anchors, Ctrl+Space cycles lines, wheel changes style, Ctrl+Alt+LMB copies/applies a template, RMB cancels.
- Colors are stored in the marking records.
- GPU rendering in `road.frag` draws lines, crosswalks, and filler patterns per pixel.
- Markings attach to the junction pad index, so they draw only on their own pad.

### What is still missing

| Missing IMT feature | Reverse-engineered behaviour to add |
|---|---|
| Dedicated Points tab and lane-derived To/From points | Generate points from lane edges and stop lines, not only from the pad perimeter. Store lateral and longitudinal offsets. Support numeric input, scroll steps, and Shift+Click selection. |
| Full line styles | Add **Solid and Dashed** and **Perpendicular**. Add explicit dash and double-line offset controls in the editor. |
| Missing crosswalk styles | Add **Parallel Dashed** and **Solid**. Preserve the existing crosswalk style as an option where needed. |
| Rule system | Let two marking lines intersect. Split a line into parts at intersection points. Give each part its own style, color, and offset. Define overlap priority. |
| Line segments and curves | A line is currently one straight segment between two anchors. IMT lines can consist of several parts. Curved marking lines are not supported. |
| Templates for all categories | Save and apply crosswalk, filler, and grouped-object templates. Add template editing, deletion, naming UI, and a default template for each style. Editor currently has only one clipboard template. |
| Line and template grouping | Group several marks so one edit, copy, rotate, or delete affects the whole group. |
| Color editing | The data stores RGB, but the editor does not open a palette, RGBA sliders, or recent-color list. |
| Style shortcuts | Current Shift/Ctrl shortcuts mean crosswalk/drag. IMT uses Shift/Ctrl after the first point to choose solid/double styles. Add a clean modifier map or a style menu. |
| Delete workflows | Add individual delete, click-start-and-end delete with red warning, Ctrl+Shift+D delete-all at a node, and delete-all-nodes. |
| Auto redraw after road geometry changes | Node anchors move with the node, but segment anchors are not remapped when `splitSegment()` runs. Node arm index anchors can also change if arms are reordered. |
| Rendering distance and visibility options | Add a distance setting, style visibility filters, and per-category display toggles. |
| Persistence | Markings and templates live only in memory. Save and load them with the road network. |
| Scale without a hard record cap | Marks share the 4096 `ROAD_SAMPLES` record budget with terrain samples. A large network can truncate markings or terrain data. |

---

## 3. Cities: Skylines road mechanics

### What the sources define

**Cities: Skylines 1 road tool**

- Four road tools: **Straight**, **Curved**, **Freeform**, and **Upgrade**.
- Upgrade changes road type and can also downgrade. Right-clicking a one-way road in upgrade mode reverses it.
- Page Up and Page Down change road elevation while placing a road. Elevation steps are 3, 6, or 12 m; the default is 12 m.
- Elevation creates elevated roads, bridges, slopes, and tunnels. The game has ground, elevated, bridge, slope, and tunnel road versions.
- Snapping controls cover other roads, angles, zoning grid, and guidelines.
- A perpendicular blue measure line appears while drawing and marks 10-unit intervals.
- Lanes have one-way, two-way, and asymmetric layouts.
- Lane changes happen only at nodes.
- Terminal nodes allow U-turns. Bend nodes act like short virtual segments.
- Junction nodes can have traffic lights and stop signs. Junctions with two segments may have markings and lane rules.
- Road Editor exposes: max slope, max build angle (up to 135°), max turn angle, min corner offset, segment length, half-width, pavement width, and height range.

**Cities: Skylines II road tools**

- Curve modes: Simple Curve (start, bend, end), Complex Curve (start, bend 1, bend 2, end), and Continuous (start, bend, end, then more bends).
- Grid mode: three clicks for corner, width, and length.
- Parallel mode: build two roads at a fixed distance, from 0.25 to 12 cells.
- Replace tool: change road type and add or remove grass, trees, wider sidewalks, and sound barriers.
- Elevation steps: 1.25, 2.5, 5, or 10 m.
- Cut-and-fill roads: negative elevation cuts terrain before the road becomes a tunnel.
- Elevated roads can cross existing roads when there is enough clearance.
- Crossing roads automatically create intersections where they cross.
- Highway lanes can split and merge to form ramps with acceleration and deceleration lanes.
- Roundabouts come in four sizes and adopt the lane setup of connecting roads.
- Snapping options: toggle all, existing geometry, zone cell length (8 m), 90° angles, building sides, guidelines, zone grid, and contour lines.
- Guides show angle, distance, and slope.
- Parking lots, parking structures, roadside parking, pedestrian streets, bus lanes, tram tracks, road maintenance, snowplows, and traffic accidents exist.

### What our code already does

- Node/segment road network with shared node heights.
- Two-click spline placement with automatic tangent handles.
- Automatic elevation profile with grade limit and smoothing.
- Automatic bridge, tunnel, and retaining wall classification.
- Bridge piers, guardrails, tunnel lining, and portal mask cells.
- Right-hand traffic with two directed lanes per segment, one per direction.
- Smooth lane connectors across junction pads.
- Autonomous cars that stop at crosswalk bars and respawn.
- Fixed 3.5 m half width, fixed two-lane layout.
- Flat roadside lot pads.
- Visual crosswalks, stop bars, turn arcs, hatched boxes, and custom markings.
- No explicit road elevation input, no road types, and no upgrade tool.

### What is still missing

| Missing Cities: Skylines feature | Reverse-engineered behaviour to add |
|---|---|
| Straight, Curved, Freeform, Grid, Complex, Continuous tool modes | Add a tool state machine. Straight uses two points. Simple curve uses start, bend, end. Complex uses two bends. Continuous keeps adding bends. Grid uses corner, width, length. |
| Explicit elevation control | Add Page Up/Down elevation offsets. Store start and end heights separately from terrain. Support step sizes 3/6/12 m and CS2-style 1.25/2.5/5/10 m. Show cut, fill, bridge, and tunnel modes in the preview. |
| Cut-and-fill and grade separation | Let negative elevation make a cut trench before the tunnel threshold. Let positive elevation make an embankment or bridge. Check clearance above roads and below terrain. |
| Snapping system | Add toggles and candidates for nodes, segment ends, segment interiors, angles, 90°, zoning cells, guidelines, building sides, and terrain grid. Add a snap preview marker. |
| Road guides and measurements | Show live length, heading, bend angle, grade, elevation, and clearance. Add a perpendicular measure ruler like the 10-unit line. |
| Upgrade and Replace | Click an existing segment to change width, lane count, marking style, or surface. Rebuild pads and profiles. Keep dynamic markings re-anchored. |
| One-way and reverse direction | Store lane definitions per road type. Add a one-way toggle. Right-click in upgrade mode reverses direction. |
| Bulldoze and delete | Delete a segment, remove its node if it has no other segments, merge two collinear segments, and remove orphan nodes. |
| Road types and multi-lane layouts | Define road types with half width, lane widths, forward lane count, backward lane count, shoulder, sidewalk, speed, and allowed vehicle types. Support two-way, one-way, and asymmetric roads. |
| Real lane graph | Replace the single ±0.5W lane pair with one lane per actual lane. At each node, connect each incoming lane to allowed outgoing lanes. Add lane changes only at nodes. |
| Junction control | Add stop signs, traffic lights, yield rules, turn restrictions, lane arrows, and U-turn rules. Vehicles must queue behind each other and yield at conflict points. |
| Automatic crossing intersections | When a new road crosses an existing road, split both at the crossing and create a shared node and pad. |
| Roundabouts and preset intersections | Add templates that replace a node with a ring of one-way segments and adopt incoming lane counts. |
| Lane math and ramps | Add lane split and merge tools. A road with `N+1` lanes connects an extra lane to a one-lane ramp. |
| Zoning and block grid | Generate zoning cells along both road sides on a regular grid. Clip them at junctions and avoid overlaps. Park and building placement use these cells. |
| Roadside decorations and transport lanes | Add trees, grass, sound barriers, wide sidewalks, bus lanes, tram tracks, and bike lanes as replaceable road properties. |
| Sidewalks, parking, and pedestrian paths | Add sidewalk strips, parking bays, pedestrian crossings with traffic stops, and pedestrian-only roads. |
| Road maintenance and wear | Add condition state, upkeep cost, snow clearing, and accident events if the game needs city-management systems. |
| Road names and Adjust Roads | Add names and groups so several connected segments act as one named road. |
| Underground and elevation preview | Add an underground view mode and show where tunnels cross existing tunnels or roads. |
| Collision and clearance validation | Reject roads that pass through terrain without enough overburden, hit another tunnel, or cross an elevated road without clearance. |
| Save and load | Store roads, markings, templates, road types, and elevation modes in the save file. |

---

## Highest-value gaps to add next

These give the most new behaviour for the least new architecture:

1. **Road tool modes and snapping.** Add Straight, 3-click Curve, Grid, Parallel, and upgrade/delete to the current two-click spline tool.
2. **Explicit elevation input.** Let the player raise and lower road ends. Use the existing automatic bridge, tunnel, and retaining-wall code underneath.
3. **Road types with real lanes.** Move from one lane per direction to lane arrays, one-way roads, asymmetric roads, and lane-level connectors.
4. **Junction rules tied to lane geometry.** Stop signs, signals, yields, lane arrows, and queueing. IMT markings should stay visual, as the workshop source states.
5. **IMT Rule system and full style set.** Split lines at intersections, add Solid-and-Dashed, Perpendicular, Parallel Dashed, and Solid crosswalks, and edit colors, widths, dashes, and templates.
6. **Automatic crossing intersections.** Split crossing roads using offset-curve intersections, as described by Red Blob Games.
7. **Polygon zoning lots.** Replace the fixed lot rectangles with clipped lot polygons between road offsets.
8. **Arc and biarc curve support plus curvature checks.** Add exact arc offsets and arc length, reject tight inner offsets, and add clothoid-like transitions for high-speed roads.
9. **Remove the 4096-record shared cap.** Separate terrain records, marking records, and templates, or stream them by visible chunk.
10. **Persistence.** Save and load the road graph and markings. Right now both exist only in memory.


Committed locally as **`33d29ae`** — `Add road types with real lane arrays and asphalt markings`.

**Push status:** not pushed yet.
- `git push origin main` was rejected by the repository rule requiring 2 status checks.
- `git push fork main` was denied with a 403 permission error.
- Local `main` is 1 commit ahead of `origin/main`; pushing through a branch/PR with checks enabled will be needed.

Validation before commit: `build_fast.bat check` passed, `build_fast.bat dev` linked, `sandbox_tests` passed 2152 checks, `universe_tests` passed 13 checks, plus the ad-hoc lane/road-type test.

## Review: how realistic are the road logics now?

### What is implemented

- **6 road types** with real `Lane` arrays: two-lane, one-way 2, 2+1, four-lane, one-way 3, 3+1.
- **Per-segment lane state**: offset and direction, with even lane division across the carriageway.
- **Placement/editing integration**: `T` cycles type, preview shows width/type, upgrade cycles types, reverse mirrors lanes and markings, split/delete preserve lane data.
- **Lane-level graph**: every real lane is a directed edge; connectors exist between lane endpoints across nodes; path selection has turn and lane-position bias.
- **Traffic invalidation** uses a lane-layout signature instead of only segment count.
- **Asphalt markings share the F8 renderer**: lane boundaries are emitted as marking records, and segment-anchored F8 lines/crosswalks/fillers now render on asphalt.
- **Junction markings are lane-aware**: stop bars span approaching lanes; guide arcs connect approaching lanes to leaving lanes.
- **Markings remain visual-only**, as required.

### Comparison with Cities: Skylines and Intersection Marking Tool

| Area | Current implementation | Compared with CS / IMT |
|---|---|---|
| Road types | 6 fixed layouts with uniform lane widths | CS has a much larger catalog: road hierarchy, medians, turn lanes, parking, bike/bus/tram lanes, sidewalks, speed limits, zoning, upkeep |
| One-way / asymmetric | Supported as road types, plus reversal | Core concept is present; editing individual lane counts/directions and lane math tools is missing |
| Lane graph | One edge per real lane, node connectors, heuristic path choice | CS has explicit lane connectors, lane arrows, lane-change rules, and player-controlled turn permissions |
| Junction connectivity | Nearly all incoming→outgoing lanes are connected at a node; U-turn is limited by existing gating | No per-lane turn restrictions, arrow legality, lane connector editing, or conflict-point logic |
| Junction control | Visual stop bars, guide arcs, crosswalks | CS/IMT-style signals, stop/yield rules, right-of-way, queueing, conflict yielding, and signal phases are missing |
| Traffic | A couple of demo cars following prebuilt lane paths and stopping at path stop points | No car-following queues, signal compliance, conflict avoidance, lane changes, routing, or realistic speed behavior |
| Markings | Shared line/crosswalk/filler record renderer on pads **and** asphalt; lane boundaries generated from lane layout | Good reuse, but IMT has more styles, arrows/text, stop/yield markings, split-at-intersection line handling, and richer templates |
| Intersection generation | Explicit nodes/pads only | No automatic crossing split, roundabouts, presets, lane split/merge, or ramp lane math |

### Realistic assessment

The change is a **solid lane-model foundation**, not yet CS/IMT-level traffic realism.

- **Lane geometry and road-type representation: good foundation.** Real lane arrays now exist and are consistently carried through placement, reversal, splitting, rendering, and the lane graph.
- **Junction/traffic logic: still early.** Connections are mostly geometric/all-to-all rather than rule-driven. A car can select a lane that would be illegal in a real junction because there are no lane arrows, turn restrictions, or priority rules.
- **Markings: meaningfully integrated, but not yet full IMT parity.** The important architectural step is done — asphalt uses the same marking record renderer as the marking tool. The remaining gaps are style richness, arrow/control markings, anchors across mixed node/segment geometry, and traffic behavior tied to markings.
- **Scale risk remains.** The shared `ROAD_SAMPLES` cap is still 4096, and lane markings noticeably increase record usage. The shader also scans all marking records per asphalt fragment, which will become a performance issue on larger networks.

### Most important logic to add next

1. **Rule-driven junction connections** — per-incoming-lane allowed outgoing lanes; turn restrictions; lane arrows tied to connector legality; U-turn rules per node.
2. **Junction control** — stop signs, yield, traffic lights, priority roads, conflict-point yielding, and per-lane queueing. This is the largest gap between the current lane graph and CS-like behavior.
3. **Lane topology editing** — lane split/merge, turn lanes, lane add/remove, explicit lane connectors, one-way toggle beyond cycling road types.
4. **Richer road-type schema** — per-lane width/class, median, shoulder/sidewalk, speed limit, allowed vehicle types.
5. **Marking completeness** — lane arrows/text, stop/yield markings, more IMT line/crosswalk styles, crosswalks that actually create traffic stops, stable dash phase, and mixed-anchor support.
6. **Intersection generation** — automatic crossing splits, roundabout presets, and ramp/lane-math generation.
7. **Performance and persistence** — remove or raise the 4096-record cap, optimize marking lookups, and save/load lane layouts, road types, and markings.



### Where the current implementation stands

- **Strong foundation:** real lane arrays, one-way/asymmetric road types, lane-level graph edges/connectors, lane-aware stop bars/guide arcs, and asphalt markings sharing the existing marking-record renderer.
- **Still early vs Cities: Skylines + IMT:** junctions remain mostly geometric rather than rule-driven, and traffic behavior is still a small demo rather than a simulation.
- **Markings:** architecture is right (one renderer for pads and asphalt), but IMT has much richer styles, arrows, templates, and editing UX.

### Biggest remaining gaps

1. **Rule-driven lane connectors and turn restrictions** — per incoming lane, which outgoing lanes are legal; lane arrows derived from the same data so visual arrows and pathing never disagree.
2. **Junction control and traffic behavior** — stop/yield/signals, priority roads, conflict-point yielding, crosswalk-triggered stops, car-following queues, lane changes.
3. **Lane topology editing** — add/remove lanes, split/merge, turn pockets, explicit lane connectors, one-way editing separate from road-type cycling.
4. **Richer road-type schema** — per-lane class/width, medians, sidewalks, speed limits, allowed vehicle types.
5. **Marking completeness** — arrows/text, stop/yield markings, more line/crosswalk styles, mixed node/segment anchors, stable dash phase, templates/presets.
6. **Performance and persistence** — the shared `ROAD_SAMPLES` cap, per-fragment scan of all marking records, and saving/loading lane layouts and markings.

### Recommended next step

Start with **rule-driven lane connectors + lane arrows**. It is the smallest change that makes the lane graph genuinely realistic, gives the marking renderer meaningful arrow data, and lays the groundwork for signals and yielding later.

I can start on that, or we can go deeper on any area of the comparison first.