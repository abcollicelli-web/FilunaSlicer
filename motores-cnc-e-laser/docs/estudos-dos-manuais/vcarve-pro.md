# Vectric VCarve Pro: functional inventory (from official documentation)

Purpose: a list of what VCarve Pro does and how each function behaves, so a team can design its own original CNC module. Everything below is a summary in our own words. No text, code, icons or visual style is copied. Each section names the official page it came from.

## 0. Sources and version notes

- Main source: the VCarve Pro **V12.5** online help at docs.vectric.com. It is the newest VCarve Pro reference manual published online. Index page: https://docs.vectric.com/docs/V12.5/VCarvePro/ENU/Help/page/main-window/index.html
- Vectric has since released **V13**. Its VCarve Pro help is not yet online, so V13 features come from two other sources:
  - the vectric.com product and upgrade pages: https://www.vectric.com/products/vcarve/ and https://www.vectric.com/upgrade/vcarve/
  - the Aspire V13 "What's New" page, since Aspire and VCarve share the same core: https://docs.vectric.com/docs/Aspire/V13.0/ENU/Help/page/whats-new/index.html
- The post-processor file format comes from the Aspire V12.5 page. The VCarve Pro user guide sends readers to that same chapter ("15. Advanced - Post-Processor Editing"): https://docs.vectric.com/docs/V12.5/Aspire/ENU/Help/form/post-processor-editing/index.html
- Common URL prefix used below: `https://docs.vectric.com/docs/V12.5/VCarvePro/ENU/Help/form/` (shown as **[F]**). For example, [F]Drilling%20Toolpath/index.html stands for the full URL https://docs.vectric.com/docs/V12.5/VCarvePro/ENU/Help/form/Drilling%20Toolpath/index.html.
- Pages that refused access (counted as tried): forum.vectric.com threads on two-sided registration, and the V12.5 keyboard-shortcuts page.

---

## 1. Job setup, materials and the main interface

### 1.1 Job types and job setup
Sources: [F]Job%20Setup%20Single/index.html, [F]Job%20Setup%20Double/index.html, [F]Job%20Setup%20Rotary/index.html, [F]Sheet%20Edit%20Single/index.html, [F]Sheet%20Edit%20Double/index.html

- **Job type:** Single Sided, Double Sided or Rotary (4th axis or indexer). Per vectric.com, the type can be changed after the job is created, and Multi-Sheet jobs are also supported.
- **Flat job size:** width (X), height (Y) and thickness (Z). Units are inches or mm.
- **Z zero:** at the material surface or at the machine bed.
- **XY datum:** any of the 4 corners or the centre. "Use Offset" sets a datum other than X0,Y0. While the form is open, a red square marks the datum in the 2D view, and dotted lines show X0/Y0.
- **Double-sided extras:**
  - Flip direction between sides: horizontal or vertical. Geometry and toolpaths are mirrored about that axis, so the operator must flip the stock the same way.
  - "Zero off same side" keeps Z zero at the same physical place before and after the flip.
- **Rotary job:**
  - Size is length and diameter.
  - Z zero is at the cylinder axis (recommended for accuracy) or at the surface.
  - Orientation is along X (X is the length and Y the angle) or along Y. "Flip Design" re-orients the existing artwork when the orientation changes.
- **Design scaling:** when an existing job is resized, the artwork can either scale with the job or keep its size.
- **Modelling resolution:** trades 3D model quality against speed.
  - Standard (fastest)
  - High: about 3x slower; advised for parts over about 18 in with fine detail
  - Highest: about 7x slower; advised for parts over about 48 in
  - V13 adds Ultra and Hyper (32M and 64M points).
  - Advice: keep the block only slightly larger than the part, because the resolution is spread over the whole block.
- **Appearance:** a colour or material texture for the 3D block. Individual components can have their own appearance.

### 1.2 Material setup (on the Toolpaths tab)
Sources: [F]Material%20Setup/index.html, [F]material-setup-flat/index.html, [F]material-setup-rotary/index.html

- **Summary panel** on the Toolpaths tab, with a simple or detailed view. A "Set..." button opens the full form.
- **Flat form:**
  - Active sheet (shown only).
  - Thickness.
  - Z zero per side. In two-sided jobs it applies to the current side only.
  - Model position in material: gap above the model, gap below the model, model thickness (shown only), Scale Model Height, and Modelling Plane Z (shown only). Double-clicking the slider marks snaps the model to the top, middle or bottom.
- **Rapid Z gaps:**
  - Clearance (Z1): the safe height for rapid moves.
  - Plunge (Z2): an optional lower rapid height. The tool rapids down to it, then switches to the plunge feed. It equals Z1 by default, which means no rapid plunges. It saves time on jobs with many plunges. Some engraving machines can't use it.
- **Home/Start position:** an absolute start and park position.
- **Rotary form:**
  - Diameter.
  - Z zero at the surface or the centre.
  - Gap outside the model (to the cylinder surface) or gap inside the model (to the axis).
  - The same Z1/Z2 and Home settings as the flat form.

### 1.3 Main window and panels
Sources: https://docs.vectric.com/docs/V12.5/VCarvePro/ENU/Help/page/main-window/index.html, [F]view-toolbar/index.html, [F]toolpath-list/index.html

- **Menus:** File, Edit, Model, Machine, Toolpaths, View, Gadgets, Help.
- **Tabs:**
  - Design (Drawing) tab, grouped as File, Create Vectors, Transform, Edit Vectors, Align, Offset & Layout.
  - Toolpaths tab: Material Setup, the operation icons, and the toolpath tree.
  - Sheet Management tab.
  - Layers tab.
  - Components tab (3D component tree).
  - Clipart tab.
- **View toolbar:**
  - Sheet, Layer and Level drop-downs.
  - Stack the 2D and 3D views vertically or horizontally.
  - Show or hide component previews and bitmaps.
  - Show 2D toolpath previews, as lines or solid.
  - Snapping toggles: geometry, smart and grid.
  - Pan/orbit toggle, zoom to box, zoom to all (Shift-click zooms to the active sheet only), zoom to selection.
  - Two-sided jobs: a flip indicator and an active-side toggle. The rulers turn orange when the bottom side is active.
  - Rotary jobs: a wrapped/flat 3D display toggle.
- **V13 workflow views:** Design, Preview and Assembly replace the old 2D/3D split. Each view remembers its own settings. (Aspire V13 What's New; https://www.vectric.com/upgrade/vcarve/)

### 1.4 2D view and 3D view controls
Sources: [F]2d-view-controls/index.html, [F]3d-view-controls/index.html, [F]view-menu/index.html, [F]Move%20Selection/index.html

- **2D view:**
  - Pan with the middle button, or Ctrl plus right-drag.
  - Zoom with the wheel or Shift plus right-drag.
  - Zoom box (Shift-click zooms out), zoom extents, zoom selected.
  - Multi-sheet outlines. Double-click a sheet to activate it.
- **3D view:**
  - Orbit with right-drag, or with the orientation cube.
  - Click a cube face to look at it; double-click to see the opposite face.
  - Orthographic or perspective camera.
  - Zoom box, fit and selection.
  - Rotary jobs: rotate the part around its axis in the wrapped view.
- **View menu:**
  - Guide lines: show, delete all, lock, unlock.
  - Draw the origin, modelling plane and material block.
  - Multi Sided View (shows the other side's vectors faded).
  - Auto-Wrapping View (rotary).
  - Colour shaded view, shaded background, light follows viewer, shadow shading, save shaded image.
  - Window tiling.
- **Transform handles** (2D and 3D):
  - Drag the middle to move (Alt locks to one axis). Click the middle again to move the rotation centre.
  - White corners scale proportionally (Alt for non-proportional, Shift to scale about the centre).
  - Edges scale along one axis.
  - Black corners rotate (Alt snaps to 15°).
  - After a drag, the user can type an exact value and press Enter.
  - Move form: absolute or relative move, with 9 anchor points. Shortcut M.

### 1.5 Options and calculation boxes
Sources: [F]options-dialog/index.html, [F]calculation-edit-boxes/index.html, [F]document-variables/index.html, [F]job-templates/index.html

- **Options dialog:**
  - Window and layout memory.
  - 3D view: background, anti-aliasing, smooth and shadow shading, software renderer.
  - Toolpath settings:
    - 2D, 3D and VCarve toolpath tolerances
    - Drop Tool
    - Check Depth of All Toolpaths
    - toolpath undo stack size
    - default toolpath filter mode
    - auto-open the 3D view
  - Confirmation checks:
    - toolpath/vector intersection check
    - radiused and sharp offset intersection checks
    - check before deleting a sheet's toolpaths
- **Calculation edit boxes:**
  - Any numeric field accepts arithmetic (+ - * / ^ and brackets); press "=" to evaluate.
  - Shortcut letters: W or X (material width), H or Y (height), T or Z (thickness), P (pi), I (mm to inch), M (inch to mm), ' (feet).
  - Example: "z-0.25" means 0.25 less than the thickness.
- **Document variables:**
  - Named values written as {name} inside any calculation box.
  - Created in a dialog or from the right-click menu.
  - Can be exported to and imported from a text file.
  - Can't be deleted while a toolpath uses them.
  - This makes toolpath settings parametric.
- **Job templates (.crvt):**
  - Store the job size, machine setup and optional geometry.
  - "New from template" opens a copy, so the template isn't overwritten.

---

## 2. Drawing and editing

### 2.1 Creating vectors
Sources: [F]Draw%20Rectangle/index.html, [F]Create%20Line%20-%20Polyline/index.html, plus the TOC entries for Circle, Ellipse, Polygon, Star, Arc and Freehand on the main-window page

- **Shapes:** rectangle, circle, ellipse, polygon, star, arc, polyline, freehand.
- **Rectangle:**
  - Origin, width and height.
  - Corner types: square, radiused outward, radiused inward. Green handles drag the radius.
  - Alt draws from the centre; Ctrl draws a square.
  - Quick keys while dragging, for example "0.1 R 1 X".
  - Editing an existing rectangle updates it with Apply.
- **Polyline:**
  - Click to place points. Click-drag makes Bezier spans.
  - S toggles straight/curve. T draws a tangent to an arc.
  - Space finishes but keeps the form open; Tab closes the shape.
  - Typed input: length + Enter, "X,Y" for an absolute point, or "45 A 3 L" for angle and length.
  - Form input: absolute XY, angle/length or dx/dy.
  - V12.5: arrow keys cycle the input modes in 3D.
- **V12.5:** switch from a shape tool straight into node editing.

### 2.2 Selection and node editing
Sources: [F]node-editing-mode/index.html, [F]right-mouse-click-menus/index.html, [F]edit-menu/index.html, [F]vector-selector/index.html

- **Modes:** Selection and Node Editing (toggle with N).
- **Node editing:**
  - Drag nodes, control points or whole spans. Ctrl-drag moves an arc or Bezier span without changing its shape.
  - Shift-box selects several nodes.
  - "Keep Bezier tangency" toggle.
  - Mirror mode moves opposite nodes symmetrically.
  - Exact XY can be typed after a drag, in the 3D view.
- **Right-click on a span:**
  - Convert to line, Bezier or arc.
  - Insert a point or a midpoint.
  - Cut the vector here; delete the span.
  - Reverse direction, close the vector, join open vectors.
- **Right-click on a node:** delete, smooth, cut here, set as start point, extend with a polyline, properties (exact XY).
- **Selection menu:**
  - Select all; all open; all duplicates; all on the current layer.
  - Invert the selection; select by type.
  - "Select by Part": V12.5 Smart Part Selection picks every vector inside a boundary.
  - Vector Selector.
- **Vector Selector:**
  - Filters: open, closed, circles only (with diameter and tolerance), specific visible layers or all visible layers.
  - Can be saved with a toolpath ("associate with toolpath") so the toolpath picks up its vectors again when recalculated.
  - "Set toolpath cut depth from imported vectors".
  - V13 adds selection counts, layer tick boxes, and "deferred association": a toolpath can be created before its vectors exist.
- **V13 box selection:** dragging left-to-right selects only objects fully enclosed; right-to-left selects anything touched.

### 2.3 Text
Sources: [F]Create%20Text/index.html, [F]Text%20On%20A%20Curve/index.html, [F]Convert%20Text%20To%20Curves/index.html (TOC)

- **Modes:** standard text, or text in a box (auto layout).
- **Fonts:** system fonts. "@" vertical fonts. A "Single Line" filter shows engraving (single-stroke) fonts.
- **Auto layout:**
  - Box width and height.
  - Margin: none, normal (80%) or wide (60%).
  - Vertical stretch: line spacing or character height.
  - Horizontal stretch: word spacing, kerning or character size.
- **Interactive editing:**
  - Click between letters to tighten kerning; Shift loosens, Ctrl uses bigger steps, Alt applies to the whole line.
  - The same clicks adjust line spacing.
  - Arc text: green handles bend it, red handles rotate, blue handles change the radius.
- **Other:** spell checker. Text works in both 2D and 3D (from V12.5). Convert text to curves.
- **Text on a curve:**
  - Keep the original size or fit the curve length.
  - Spacing slider.
  - Above, on or below the curve, or on its other side, with an offset distance.
  - Left, centre or right alignment (relative to the start node on closed curves).
  - Characters normal to the curve or kept vertical.
  - Drag the anchor along the curve; detach with "remove from curve".
- **V13:** text is typed directly in the view at actual size.

### 2.4 Transform, align and layout tools
Sources: [F]Alignment%20Tools/index.html, [F]Array%20Copy/index.html, [F]Circular%20Copy/index.html, [F]Copy%20Along%20Vectors/index.html, [F]Distort%20Object/index.html, [F]Nest%20Parts/index.html, [F]Plate%20Production/index.html

- **Basic transforms:** move, rotate, mirror, set size, distort. Plus group and ungroup.
- **Align:**
  - To the material: centre (F9), centre X only, centre Y only.
  - To the last selected object: centres, edges, outside top and bottom.
  - Even spacing, horizontal or vertical. Ctrl spaces in selection order; spacing can also run inside the last selected object.
- **Array copy:**
  - Rows × columns.
  - Gap or offset spacing in X and Y.
  - Symmetry options that mirror and rotate copies.
  - Displacement of alternate rows or columns.
  - Optionally group the copies.
- **Circular copy:**
  - Rotation centre.
  - Rotate the copies or keep their orientation.
  - Total angle or step angle (negative goes counter-clockwise).
  - Number of items.
- **Copy along vectors:**
  - Copy an object, or place circles of a given diameter.
  - Spacing by distance (optionally forced even) or by count.
  - Align copies to the curve, put them on a new layer, reverse direction.
- **Distort:**
  - Bounding-box envelope, along one curve, or between two curves. Optional rotated bounds.
  - "Bake" makes the distortion permanent.
- **Nesting (true shape):**
  - Tool diameter + clearance = gap between parts.
  - Border gap.
  - Rotation in steps; mirroring.
  - Parts inside holes of other parts.
  - Two-sided nesting.
  - Remove originals or copy them.
  - Filler part to use up spare space.
  - Start corner and fill direction (X or Y).
  - Copies per part.
  - Nest boundary taken from a layer, with exclusions.
  - Target sheets, and how new sheet copies are created.
  - V12.5: nest onto a chosen sheet without creating new sheets.
- **Plate production (mail-merge for signs):**
  - Mark fields in the template as !!FIELD!!.
  - Load a CSV or text file (comma, tab, semicolon or space; optional header row).
  - Map each field to a column or to a counter with a number format.
  - Sheet margins, spacing between plates, an automatic plate count.
  - Optionally create toolpaths for every plate.
  - Overflow goes to new layers or new sheets.
- **V13:**
  - Finger Joint tool: matching fingers and slots from two selected edges, with fit and clearance. It updates when the thickness changes.
  - Split to Sheets.
  - Copy or move to a new sheet.
  - Rotate Sheet by 90°.
  - Rotate to Align.

### 2.5 Editing vectors: booleans, offsets, fillets, joins, curve fitting
Sources: [F]weld-vectors/index.html, [F]Offset%20Vectors/index.html, [F]Create%20Fillets/index.html, [F]Join%20Vectors/index.html, [F]Fit%20Curves%20to%20Vectors/index.html, [F]Interactive%20Vector%20Trim/index.html, [F]Vector%20Boundary/index.html, [F]Create%20Vector%20Texture/index.html, [F]Vector%20Validator/index.html

- **Booleans:**
  - Weld: union of overlapping closed shapes. The holes inside letters are kept.
  - Subtract and Overlap (intersect) are separate tools.
  - Trim Objects; Extend Vectors.
- **Interactive trim:**
  - Click a span to delete it back to the nearest intersections.
  - Drag across several spans to trim them all.
  - Optionally rejoin the pieces afterwards.
  - Groups must be ungrouped first.
- **Offset:**
  - Outward or inward on closed shapes; left or right on open ones (depends on vector direction).
  - Distance.
  - Sharp or rounded offset corners.
- **Fillets:**
  - Normal (a design radius).
  - Dog-bone: a relief circle into the corner.
  - T-bone: a relief along one side, for tight slots. The user can pick the side.
  - Hover a corner and click to apply; type a radius, or drag it in 3D.
  - If the radius is impossible, a warning appears and the largest possible fillet is used.
- **Join:**
  - Join open vectors within a tolerance.
  - Join or close with a smooth curve, a straight line, or by moving end points.
- **Curve fitting:**
  - Fit with arcs, Beziers or lines, within a tolerance.
  - Keep sharp corners above a maximum angle.
  - Replace the originals or keep them.
- **Vector boundary:** offset boundary, or a "rubber band" hull.
- **Vector texture:** a generated wavy-line pattern (angle, maximum spacing with variation, wavelength, amplitude, noise), optionally limited to selected shapes.
- **Vector validator:**
  - Finds overlaps, intersections and zero-length spans in the selection or in all visible vectors.
  - Marks problems on the drawing.
  - Only zero-length spans can be fixed automatically.
  - A V-carve mode ignores intersections inside text.

### 2.6 Bitmaps and tracing
Sources: [F]Trace%20Bitmap/index.html, [F]import-vectors/index.html, [F]Edit%20Picture/index.html and [F]crop-bitmap/index.html (TOC), https://www.vectric.com/products/vcarve/

- **Import:** BMP, JPG/JPEG, GIF, TIF, PNG, and WebP from V12.5. Images can be faded; from V12.5, faded images keep their colours.
- **Edit and crop pictures.**
- **Trace bitmap:**
  - Black/white with a threshold, or colour (up to 16 colours, with a slider for how many).
  - Link colours together; pick colours from the image.
  - Trace only a dragged rectangle.
  - Corner fit from loose to tight.
  - Noise filter (minimum pixel size).
  - Preview, then Apply.
  - V13 adds a "sketch" trace option.

### 2.7 Dimensions, measuring, snapping and guides
Sources: [F]Dimensions/index.html, [F]Measure%20-%20Inspect/index.html, [F]snapping-options-dialog/index.html

- **Dimensions:**
  - Types: length (any direction), horizontal, vertical, angle, and arc radius or diameter.
  - Decimal places; font and height; offset; custom text.
  - Placed on a "Dimensions" layer.
  - Text snaps to the middle (Shift turns that off).
  - V12.5: control points can be edited, and values update when the part is scaled.
- **Measure/Inspect:**
  - Between 2 points: distance, angle, dX/dY, live cursor position.
  - Click a span: its type, length and end points, plus the whole shape's area, perimeter and span count.
- **Snapping (F4):**
  - Cursor coordinates.
  - Snap to guides, and guides snap to geometry.
  - Grid spacing.
  - Distance snapping that depends on zoom.
  - Job centre and corners.
  - Fixed nudge distance (Ctrl+Shift+arrows).
  - Snap radius in pixels.
  - Geometry snaps: end points, midpoints, centres, intersections.
  - Smart snaps: object bounds, horizontal/vertical lines through nodes, tangents, perpendiculars, connecting lines, angle constraints, job edges and centre lines, end-point alignment.
  - Hold Shift to turn snapping off for the moment.
  - V12.5: grid and guide lines are shown in 3D, with adjustable colour and thickness.

### 2.8 Layers, sheets and clipart
Sources: [F]Layer%20Management/index.html, [F]Sheet%20Management/index.html, [F]Clipart%20Tab/index.html, [F]3d-design-and-management/index.html, [F]component-tree/index.html

- **Layers:**
  - Create, rename, colour, show/hide, lock, set active.
  - Move or copy objects to a layer.
  - Select all vectors on a layer; delete; merge.
  - Reorder by drag and drop.
  - Filter to layers used on the current sheet.
  - V12.5: duplicate a layer and hide empty layers.
- **Sheets:**
  - Separate stock blocks in one project. Each has its own size, Z zero and datum.
  - Add (copies the selected sheet), duplicate with everything on it (V12.5), hide, delete (at least one must remain).
  - Duplicated toolpaths are flagged with a red "!" until they are recalculated.
- **3D components (import and arrange only in VCarve Pro):**
  - Components on Levels, combined by Add, Subtract, Merge (high), Low or Multiply.
  - Mirror modes; tilt, fade and base height; appearance.
  - Bake components (V12.5).
  - Model tools: Add Zero Plane, Smooth Selected Components, Scale Model Z Height.
  - Creating 3D shapes from vectors, textures from images, split components and sculpting are Aspire-only.
- **Clipart:**
  - V3M 3D clipart and 2D vectors.
  - Library folders; a local file browser.
  - An online clipart toggle for signed-in users.
  - Drag into the 2D or 3D view.

---

## 3. Toolpaths

### 3.0 Common to most toolpath forms
Sources: [F]uiProfileMachineForm/index.html and the other toolpath forms below

- **Start depth (D):** where the cut begins, for example the floor of an earlier pocket.
- **Cut depth (C):** measured from the start depth.
- **Tool:**
  - Select from the tool database.
  - Edit: changes the cutting data for this toolpath only, not in the database.
  - Hovering the tool name shows where in the database it came from.
- **Pass control:**
  - The number of passes comes from the tool's pass depth.
  - By default a pass may vary by up to 15% to save a pass; "Maintain exact step depth" turns that off.
  - Pass editor: a list plus a diagram; add a pass by double-clicking.
  - "Set last pass thickness".
  - "Set associated passes" (from the tool).
  - "Number of passes" for evenly spaced passes.
- **Safe Z and Home:** both come from Material Setup.
- **Project toolpath onto 3D model:** drops a 2D toolpath onto the model surface. The depth is capped at the bottom of the material.
- **Vector Selection:** automatic selector, used by templates.
- **Name.**
- **Use vector selection order**, or let the software optimise the order for time.

### 3.1 Profile
Source: [F]uiProfileMachineForm/index.html

- **Side:** outside, inside or on for closed shapes; left, right or on for open ones. Nested shapes (such as the hole in an "O") are handled automatically.
- **Direction:** climb or conventional.
- **Allowance offset:** a negative value cuts smaller than the shape; a positive value leaves stock.
- **Separate last pass:**
  - Earlier passes leave a last-pass allowance; the final pass cuts to size.
  - The last pass can run in the reverse direction.
  - A warning appears if the allowance exceeds a third of the tool diameter.
- **Use vector start point:** the cut starts at the shape's start node (shown green; moved with node editing).
- **Tabs:**
  - Length and thickness.
  - 2D tabs: the tool lifts over them.
  - 3D tabs: triangular, so the machine doesn't stop for Z moves.
  - Placement: see 3.15.
- **Ramps:**
  - Smooth (by distance or angle), with an option to ramp only within the lead-in.
  - Zig-zag (by distance, or by angle and distance).
  - Spiral: ramps around the whole perimeter; can't be combined with leads.
- **Leads:**
  - Straight (angle and length) or circular (radius and length).
  - Optional lead-out.
  - Overcut past the start point.
- **Order:** selection order, left to right, bottom to top, or grid. Several can be ticked; the fastest is used. Inner shapes are always cut before outer ones.
- **Start points:** keep the existing ones, optimise, or nearest to a chosen corner of the bounding box.
- **Corners:**
  - Sharp external corners: the tool path follows the vector angle.
  - Sharp internal corners: adds a small 3D move so a V-bit tip reaches the corner.

### 3.2 Pocket
Source: [F]uiPocketMachineForm/index.html

- **Multi-tool list:** the first tool clears as much as it can; later tools clean up what remains. The list order should match the cutting order.
- **Strategy:**
  - Offset: climb or conventional. Tail moves are added automatically when the stepover is over 50%.
  - Raster: angle from 0 to 90°.
- **Profile pass:** first, last or none.
- **Pocket allowance:** positive leaves a wall; negative enlarges the pocket.
- **Ramp plunge moves.**
- **Islands:** inner shapes are left uncut; nested shapes are handled automatically.
- **V12.5:** fewer retracts between depth passes ("optimized pocketing").

### 3.3 Drilling
Source: [F]Drilling%20Toolpath/index.html

- **Holes:** the selected vectors (circles) become drill positions.
- **Peck drilling:**
  - The peck depth is the tool's pass depth.
  - Retract gap R, measured either above the starting cut (full retract, best chip clearing) or above the previous peck (faster).
- **Dwell** at the bottom of each peck, in seconds. The post-processor needs a dwell block.
- **Order:** selection order, or optimised.
- **V12.5:** the preview animates the pecking.

### 3.4 Drill Bank (Advanced Machining Module add-on)
Source: [F]Drill%20Bank%20Toolpath/index.html, [F]advanced-machining-module/index.html

- **Template:**
  - Number of horizontal and vertical drills.
  - Central (reference) drill; pitch.
  - Per drill: tool number and diameter.
  - A live preview of the layout.
- **Matching:** pitch tolerance and diameter tolerance.
- **Peck option.**
- **Same add-on also brings:**
  - cutter compensation (G41/G42)
  - cabinet software import (CabinetParts Pro, CabinetSense, KCD, Mozaik, or a custom mapping file)

### 3.5 V-Carve / Engraving
Source: [F]VCarve%20Toolpath%20Creator/index.html

- **Tool:** a V-bit, engraving tool or ball nose.
- **Start depth.**
- **Flat depth (F):** optional. Without it, the cut runs to full depth in several Z passes.
- **Clearance tools:**
  - A list of end mills, ball noses or engraving tools to clear flat areas. Without one, the V-bit clears the flats itself.
  - First-tool strategy: offset or raster (with angle).
  - Climb or conventional per tool.
  - Ramp plunges.
  - Corner sharpen: only for the second or later tool. It lifts an engraving tool so its smaller tip reaches narrow areas.
- **Vector start points.**
- **Selection order.**
- **Tool database fields used:** V-bit final-pass stepover and clearance-pass stepover.

### 3.6 VCarve Inlay (Pro only)
Sources: [F]VCarve%20Inlay%20Toolpath/index.html, [F]vcarve-inlay-toolpath-plug/index.html, [F]vcarve-inlay-toolpath-pocket/index.html

- **Pocket depth:** the maximum. The actual depth depends on the shape and the V angle.
- **Glue gap:** the space between the plug top and the pocket floor. It must be more than 0 and less than the pocket depth; typical values are 0.02–0.2 mm.
- **Surface clearance:** the gap between the plug's lowest point and the pocket's highest point. Larger leaves more to plane off; smaller gives a sturdier plug.
- **Tools:** one V-bit plus optional clearance tools. The clearance tools leave an allowance for the V-bit.
- **Plug placement:** on the same sheet (mirrored in place) or on another sheet (mirrored to its centre).
- **Plug outer boundary:** to the sheet limits, around the vector only, or a boundary offset.
- **Output:** two separate toolpath sets, Pocket and Plug. After creation they are no longer linked.
- **To change the V-bit,** delete and recreate both.

### 3.7 Inlay (2D, straight-wall)
Sources: [F]Create%20Inlay%20Toolpath/index.html, [F]uiPocketMachineFormInlay/index.html

- **Male part:**
  - Straight: a profile that rounds outer corners by the tool radius.
  - Stepped: a "push-through" part with step depth and step width, for parts that sit on a shelf behind a sign.
- **Female part:**
  - Pocket: corners rounded to the tool radius; large and small tools.
  - Hole: a profile.
- **Allowance:** typically 0.25–0.5 mm, usually applied to the female part.
- **Rule:** the same tool must cut both parts.

### 3.8 Fluting
Source: [F]Fluting%20Toolpath/index.html

- **Depth:** start depth + flute depth.
- **Flute type:**
  - Ramp over the full length.
  - Ramp at the start.
  - Ramp at the start and end.
- **Ramp size:** an exact length, or a % of the maximum (half the length when both ends ramp).
- **Ramp shape:** linear or smooth.
- **Ramp end:** chosen by the vector's start point.
- **Common use:** projected onto 3D or wrapped for columns.

### 3.9 Prism
Source: [F]Prism%20Carving%20Toolpath/index.html

- **Start depth; prism depth.** If the prism depth is too shallow, the top comes out flat.
- **"Set depth for full prism":** calculates the depth from the widest part of the shape and the tool angle.
- **Climb or conventional.**

### 3.10 Quick Engrave
Source: [F]Quick%20Engrave/index.html

- **Depth:** for normal engraving tools and end mills.
- **Diamond drag:**
  - A pressure (spring preload) setting.
  - The preview depth comes from the tip angle and line width.
- **Nose cone option:** for uneven stock; the cutter sticks out by the engraving depth.
- **Strategy:** outline, or fill (3 patterns).
- **Stepover:** set by hand, not taken from the tool database.
- **Passes.**
- **Immediate output:** choose a post-processor, add the side name, "output direct to machine" when supported.

### 3.11 Texture
Source: [F]Texture%20Toolpath/index.html

- **Random scallop texture:**
  - Maximum depth, and minimum depth as a %.
  - Maximum length, and minimum length as a %.
  - Maximum overlap %, with variation.
  - Stepover; angle.
- **Pattern from vectors:** the selected vectors become the pattern instead. Optional ramp at the start and end, using fluting moves.
- **Boundary offset:** keeps the texture away from pocket walls.
- **Pass depth:** not used. The maximum depth must be within what the tool can cut in one pass.

### 3.12 Moulding
Source: [F]uiExtrudedToolpathForm/index.html

- **Rails:** one or more drive rails, with reversible direction and start point.
- **Profile:** an open cross-section, selected with Ctrl. It can be reversed. On closed rails it hangs on the outside.
- **Z position:** a slider or a typed value.
- **Finish:**
  - Stepover, with "vary stepover" for steep areas.
  - Skip flat regions.
- **Roughing:**
  - An optional larger area-clearance tool, as a separate [Clear] toolpath.
  - Machine flat regions; ramp plunges.
  - Machining allowance.
- **Corners and ends:**
  - Sharp (mitred) corners.
  - Boundary offset past the profile ends: at least the tool radius + about 10%, or automatic.

### 3.13 Photo V-Carve and Sketch Carving
Sources: [F]PhotoVCarveStrategy/index.html, [F]SketchCarvingForm/index.html

- **Photo V-Carve:**
  - Start depth; maximum carving depth.
  - Stepover retract.
  - Strategy: raster, hatch, or along selected vectors.
  - Line spacing (% of the tool width at full depth); line angle.
- **Sketch carving:**
  - Source: a bitmap or a 3D model.
  - Start depth; flat depth.
  - Tools: ball nose, tapered ball nose, V-bit or engraving tool only.
  - Boundary: the image/model edge, a vector or a level, with a boundary offset.
  - Line thickness slider (0–100).
  - V12.5 adds a 3D preview. V13 adds an outline on/off option.

### 3.14 Chamfer and Thread Milling
Sources: [F]ChamferStrategy/index.html, [F]ThreadMillingStrategy/index.html

- **Chamfer:**
  - Start depth.
  - Angle: fixed by the V-bit, or editable for round-nose tools.
  - Width and depth (linked).
  - Maximum depth (shown only).
  - Overcut: so a V-bit cuts with its side, not its tip.
  - Inside or outside the vector; sloping up or down.
  - Climb or conventional.
  - The 2D preview shows slope lines and arrows.
- **Thread milling:**
  - Start depth; maximum depth. The thread length is calculated.
  - Tools: single-point or multi-point. Size S, height H, diameter D, angle A (60° is best), offset O; multi-point tools add the threaded length.
  - Pitch presets: ISO metric and Unified (inch).
  - Pitch is locked for multi-point tools.
  - Major diameter.
  - Fit tolerance (cuts deeper).
  - Option to create a circle for pocketing out the inside of an internal thread.
  - Internal or external thread.
  - Right- or left-hand thread.
  - Spiral down or up.

### 3.15 Tabs
Source: [F]Toolpath%20Tabs/index.html, [F]uiProfileMachineForm/index.html

- **Automatic placement:** a fixed number per shape, or a fixed distance between tabs.
- **Options:** first tab at the start point; avoid corners and curves where possible.
- **Interactive:** click to add, click a tab to delete, drag to move; delete all.
- **V13:**
  - Line Tabs: draw one line to place tabs on every part it crosses.
  - "Tab-aware waste removal": in the preview, the waste can be removed so parts come free.

### 3.16 3D roughing and finishing (import-only 3D in VCarve Pro)
Sources: [F]Rough%20Machining%20Toolpath/index.html, [F]Finish%20Machining%20Toolpath/index.html, https://www.vectric.com/compare/, https://www.vectric.com/products/vcarve/

- **VCarve Pro 3D limits:**
  - No 3D modelling.
  - Unlimited V3M clipart, but only **one** external 3D model (STL, OBJ, 3DS, SKP, 3D-mesh DXF, VRML, 3DM and others).
- **Rough:**
  - Boundary: model, material, selected vectors or selected level, with a boundary offset. The tool tip stays inside the boundary.
  - Machining allowance.
  - Z-Level strategy: profile first, last or none; level by level or depth-first; reverse step direction.
  - 3D Raster strategy: better for shallow parts.
  - Raster along X or Y.
  - Avoid machined areas (not always faster).
  - Ramp plunges.
- **Finish:**
  - A multi-tool list for rest machining.
  - The same boundary options.
  - Offset strategy (climb or conventional, plus a stepover retract with a cusp warning) or raster (angle 0–90°).
  - Rest machining: minimum detail; boundary offset for the leftover areas.
  - A single pass that ignores pass depth.
  - Typical stepover 8–12% of the tool diameter.

### 3.17 Laser Module (paid add-on)
Sources: [F]laser-module/index.html, [F]Laser%20Cut%20-%20Fill/index.html, [F]Laser%20Picture/index.html, [F]LaserSketchCarvingForm/index.html (TOC), [F]adapting-a-post-processor-for-lasers/index.html

- **Laser Cut/Fill:**
  - Power %; move speed.
  - Cut depth, with the number of passes calculated from pass depth; repeats.
  - Overscan.
  - Cut outside or inside with kerf compensation, or "on".
  - Allowance.
  - Hatch fill: stepover, angle, cross-hatch, outline.
  - Fill everything together or each region separately.
- **Laser Picture:**
  - Power; speed; passes; overscan.
  - Raster, hatch or along vectors.
  - Dither option.
  - Line spacing and angle.
- **Laser sketch engraving:** new in V12.5.
- **Burn simulation:** the surface darkens instead of material being removed. Calibrated per tool with "Maximum burn rate".
- **Immediate output:** post-processor choice; direct output.
- **Laser tool type** in the database. The post-processor needs laser support (see 6.3).

### 3.18 Toolpath management: templates, merge, array copy, list, tiling, keep-out zones
Sources: [F]toolpath-list/index.html, [F]toolpath-templates/index.html, [F]load-toolpath-template/index.html, [F]Create%20Merged%20Toolpath/index.html, [F]Create%20Array%20Copy%20Toolpath/index.html, [F]toolpath-tiling-manager/index.html, [F]KeepOutZonesForm/index.html, [F]recalculate-all-toolpaths/index.html, [F]edit-toolpath/index.html, [F]toolpaths-menu/index.html

- **Toolpath tree:**
  - A tick box shows or hides each toolpath. An icon shows the tool type.
  - Double-click to edit; the linked vectors are reselected.
  - Up/down arrows set the preview and output order.
  - Groups: create empty, group the visible ones, drag in and out. Groups belong to a sheet.
  - Sheet filter.
  - Right-click:
    - Show/hide variants, including "show all with this tool".
    - Rename, duplicate.
    - Recalculate this, the visible ones, or all.
    - Delete this, all invisible, all visible, or all.
    - Copy or move to another sheet or side (V12.5).
  - V12.5 marks toolpaths that need recalculating. Multi-tool names include the tool names.
- **Recalculate all:** used after artwork or material changes. Toolpaths don't update by themselves.
- **Templates:**
  - Save one toolpath, or all visible toolpaths, with full settings.
  - Loading creates empty toolpaths; the user selects vectors or uses the saved selectors, then calculates.
  - A dialog handles missing layers: create them, delete the toolpaths, or keep them.
  - Can be applied to all sheets (Ctrl+Open).
- **Merge visible toolpaths (same tool):**
  - Tries several ordering strategies and keeps the fastest.
  - "Merge by part" groups related contours.
  - Feeds and speeds can vary inside the merged toolpath.
- **Array copy toolpath:**
  - Rows × columns, by offset or gap.
  - Copies stay linked to the source.
  - "Minimize tool changes" groups same-tool work across all copies.
  - Hiding a source drops it from output.
- **Tiling (for jobs larger than the bed):**
  - Individual tiles in X and Y, or feed-through strips in X or Y.
  - Tile size; overlap (at least the tool radius for V-bit work).
  - Smallest tile first or last.
  - Preview colours.
  - "Output tiled toolpaths" when saving.
- **Keep-out zones:**
  - Built from closed vectors plus a clearance.
  - Rapid moves at clearance height are routed around them.
  - The post-processor uses a "straight rapid" block, which can force G1 moves.
  - Toolpaths that cross a zone only raise a warning; they aren't blocked.
- **Other Toolpaths-menu items:**
  - Drawing toggles: 2D previews, solid previews, rapid, plunge, retract and join moves.
  - Preview simulation quality.
  - Create Job Sheet.
  - Materials; Tool Database.
- **V13:**
  - Remove Duplicate Toolpaths, with a preview.
  - Copy or move groups of toolpaths between sheets and sides.
  - Create toolpaths before their vectors exist.

### 3.19 Preinstalled gadgets (toolpath-related)
Sources: [F]gadgets/index.html, [F]keyhole-toolpath/index.html, [F]drag-knife-toolpath/index.html, [F]create-rounding-toolpath/index.html, [F]wrapped-fluting-layout/index.html, [F]wrapped-spiral-layout/index.html (TOC), [F]job-setup-sheet-editor/index.html (TOC)

- **Keyhole:**
  - Entry circles are selected first.
  - Slot direction, depth and length.
  - Optional preview vectors (entry and slot diameters, layer).
  - An end mill supplies the feeds.
- **Drag knife:**
  - Blade offset.
  - Tolerance angle for swivel moves.
  - Cut depth; swivel depth.
  - Passes.
  - Use the vector start point (the blade is assumed to point +X).
  - Feed and plunge rates.
- **Rounding (rotary):**
  - Square or round blank.
  - Radial, raster or optimised raster (square stock only).
  - Allowance.
  - Tool data is fixed once selected.
- **Wrapped fluting layout:**
  - Number of flutes.
  - Start and end distances.
  - End coves.
  - Creates vectors only, not toolpaths.
- **Other gadgets:** wrapped spiral layout, Celtic weave creator, setup sheet editor.

---

## 4. Tool database
Sources: [F]Tool%20Database/index.html, [F]tool-database-material-management/index.html, [F]tool-database-machine-management/index.html, [F]tool-database-name-format/index.html, [F]remote-tool-databases/index.html (TOC), [F]tool-database-cloud-version-selector/index.html (TOC)

- **Tool types:**
  - Machining tools: end mill, radiused end mill, ball nose, tapered ball nose, V-bit, engraving.
  - Drill; diamond drag.
  - Form tool: round-over, ogee, or a custom profile drawn as the right half at true scale.
  - Thread mill (single-point or multi-point; geometry in 3.14).
  - Laser (with the add-on).
- **Geometry fields:**
  - Name (built from a format); type.
  - Diameter (inch or mm); flute count.
  - Type-specific values: angle, tip radius, flat diameter, and others.
  - Notes, with clickable links.
- **Cutting data:**
  - Pass depth; stepover (tail moves when over 50%).
  - V-bit only: final-pass stepover and clearance-pass stepover.
  - Spindle speed (RPM).
  - Feed rate and plunge rate, per second or per minute.
  - Chip load, shown only and calculated from flutes, RPM and feed.
  - Laser: power, kerf and maximum burn rate.
- **Data per material and per machine:**
  - Only the active machine + material pair is shown.
  - New data can start from defaults, be copied from the same tool in another material, or be copied from an identical tool.
- **Tool numbers** (for ATC): set per machine and shared across materials.
- **Material management:** add, duplicate (optionally copying the cutting data), delete (removes its data from every tool), rename.
- **Machine management:**
  - Name.
  - Per-axis acceleration (X/Y/Z plus rotary). Used only for time estimates.
  - Linked post-processors, each following the latest version or pinned to one. One is the default.
  - Cutting data; optional identifying fields.
- **Tree:**
  - Groups; drag-and-drop.
  - Copy a tool (geometry only); delete (with all its data).
  - Export or import a tool or a group, merging with or without overwrite.
  - Online upload and download through a V&Co account; remote databases from a URL.
- **Naming templates:**
  - Brace variables (type, diameter, angles, flutes, stepover, feeds, tool number, material, machine and more).
  - Modifiers: upper or lower case, decimals, inch fractions.
- **V13:**
  - Live search, including notes.
  - A filter that hides tools without data for the chosen material.
  - Animated tooltips.

---

## 5. Preview, simulation, time estimates and warnings
Sources: [F]Preview%20Toolpaths/index.html, [F]Toolpaths%20Summary/index.html, [F]KeepOutZonesForm/index.html, [F]options-dialog/index.html, https://docs.vectric.com/docs/V12.5/VCarvePro/ENU/Help/page/whats-new/index.html, Aspire V13 What's New

- **Material look:**
  - A solid colour, or a material texture (wood, metal, stone, plastic). Custom JPG/BMP/TIF textures of about 1000 px can be added.
  - Machined-area colour: the material colour, a surface colour (to fake painted stock), one global fill, or a per-toolpath colour.
  - Lithophane backlit mode with a brightness slider.
- **Animation:**
  - Animate material removal; draw the tool to scale as a wireframe.
  - Simulation controls: run, single step, run to the next retract.
- **Scope:** preview the selected toolpath, all toolpaths, visible toolpaths, or all sides (two-sided).
- **Other preview functions:** reset to a solid block; save an image (BMP, PNG, JPG or GIF); quality setting; V12.5 separate surface colour.
- **2D previews:** line or solid footprints. Rapid, plunge, retract and join moves can be drawn.
- **Time estimate:**
  - Per toolpath and for all visible toolpaths.
  - Rapid rate.
  - A scale factor, to calibrate against real run times.
  - V12.5: acceleration-aware estimates from the machine's acceleration values.
  - Notes field.
- **Warnings:**
  - Keep-out zone crossings (3D view and a pop-up).
  - Vector/toolpath intersection checks; offset intersection checks.
  - "Check depth of all toolpaths" option.
  - Last-pass allowance over a third of the tool diameter.
  - Moulding profile taller than the material.
  - Thread-mill and fillet limit warnings.
  - Duplicate tool numbers and ATC errors when saving.
  - V13: model position check (opens Material Setup when the model doesn't fit).
- **Rotary preview:** only approximate. A flat model is stretched for display, so round holes look oval.
- **Not documented:** no collision check for the holder, shank or spindle, and no machine kinematics. The simulation is material removal by the tool shape only.
- **V13:**
  - Solid toolpath previews in 3D.
  - Assembly view: fit simulated parts together.
  - Double-click the waste to reveal the finished part.
  - Multi-sheet 3D view.

---

## 6. Post-processors, machines, output and machine connection

### 6.1 Saving toolpaths
Source: [F]Save%20Toolpaths/index.html, [F]Quick%20Engrave/index.html

- **Choices:** pick a machine, then a post-processor linked to it (with "add post-processors").
- **Output modes:**
  - The selected toolpath.
  - Visible toolpaths to one file (same tool, or an ATC).
  - Visible toolpaths to one file per toolpath (name prefix, "group where possible" for consecutive same-tool toolpaths, files named like _1-3).
- **ATC files:** each toolpath carries its tool number. Checks catch a post without ATC support and duplicate tool numbers.
- **Order:** follows the toolpath list.
- **Other options:** output tiled toolpaths; add the side to the name; output direct to machine (when the post supports it).
- **Job sheet:** a standalone HTML file per sheet, or per side (_Top/_Bottom). It holds:
  - a layout thumbnail
  - the material setup, home and clearance
  - each toolpath's tool and time
  - feeds, plunge rates and speeds
  - (Source: [F]create-job-sheet/index.html)

### 6.2 Machine configuration
Sources: [F]machine-menu/index.html, [F]kickstarter-wizard/index.html, [F]getting-started-online-machine-configuration/index.html, [F]manual-machine-configuration/index.html (TOC), [F]search-for-machine-online/index.html (TOC)

- **Machine menu:**
  - Machine Configuration; Add Machine.
  - Install offline package (.vpkg).
  - Search for machine online.
  - Post-Processor Management; Install Post-Processor; Update Post-Processor Database.
- **First run (Kickstarter wizard):** sign in, register, search online for the machine, or configure it by hand.
- **Machine packages:** include compatible posts and starter feeds and speeds. From V13 they can also carry acceleration values.
- **One-time setup advice:**
  - The post's units must match the controller.
  - Check the axis orientation by jogging.
  - Starter feeds must be checked against the manufacturer's data.
  - (Source: https://docs.vectric.com/docs/V12.5/VCarvePro/ENU/Help/page/user-guide/index.html)

### 6.3 Post-processor management and .pp format
Sources: [F]post-processor-management/index.html, [F]post-processor-content/index.html, [F]post-processor-change-log/index.html (TOC), https://docs.vectric.com/docs/V12.5/Aspire/ENU/Help/form/post-processor-editing/index.html, [F]adapting-a-post-processor-for-lasers/index.html

- **Management:**
  - Posts are plain text files (.pp).
  - Custom posts live in a My_PostP folder.
  - Actions: View, Changelog, Customize (copies the nearest standard post), Delete (custom posts only), Install, and Update the list (needs internet and a login).
  - Machines can pin a post version.
  - Syntax errors are reported, with line numbers, when the software restarts.
- **File structure (our summary):**
  - **Comment lines.**
  - **Global settings:**
    - post name; file extension; units
    - direct-output and print-direct modes
    - line ending; line-number start, increment and maximum
    - minimum and maximum arc radius (tiny arcs become lines; huge arcs become segments)
    - maximum line length; maximum rotation step
    - fixed rapid speed
    - rapid plunge to start Z
    - "first toolpath new segment"
    - character substitution (for characters the controller rejects)
    - spindle speed range mapping
    - rotary wrap in X or Y; inverse-time mode
    - laser support flag
    - tape splitting (maximum lines, tolerance, file-name pattern)
  - **Variable definitions:**
    - Each one gives the name, output label, condition (always or only when changed), prefix, number format and multiplier.
    - Format flags: justification, sign, zero-padding, forced decimal point.
    - The multiplier converts units, signs or angles.
  - **Variable groups:**
    - feeds (feed, cut, plunge, inverse time) and spindle speed
    - tool number and previous tool number; tool name, notes and diameter
    - power; dwell
    - X/Y/Z/A positions; home positions; safe Z
    - arc centres (incremental and absolute), start and mid points, radius, angle
    - material size and limits; origin; Z zero reference
    - wrap diameter
    - toolpath and file names and paths; tools and toolpaths used; notes; date and time; product name
    - drill-bank bitmasks
    - cutter compensation code
  - **Blocks:**
    - Start: HEADER, SPINDLE_ON.
    - Tools: TOOLCHANGE (each change after the first), NEW_SEGMENT (a new toolpath with the same tool).
    - Rapids: INITIAL_RAPID_MOVE, RAPID_MOVE, STRAIGHT_RAPID (used with keep-out zones).
    - Feeds: FIRST_FEED_MOVE, FEED_MOVE, FEED_RATE_CHANGE.
    - Arcs, clockwise and counter-clockwise: first, normal, helical, and helical-plunge versions.
    - Z moves: FIRST_PLUNGE, PLUNGE, RETRACT.
    - Other: DWELL; FOOTER.
    - Jet tools: JET_TOOL_ON, JET_TOOL_POWER, JET_TOOL_OFF.
    - Drill bank blocks (pattern mode or per-drill mode, which can't be mixed).
    - Cutter compensation: left, right, off.
- **Laser adaptation:**
  - Set the laser support flag.
  - Add a POWER variable (GRBL: an S word scaled to 0–1000).
  - Jet blocks use M4/M5.
  - Add power to every feed-move block.
  - Keep M3 in a separate SPINDLE_ON block for router work.
  - Fire the laser only after reaching Z.

### 6.4 Arcs and output formats
- **Arc output:** arcs and helical arcs are written natively when the post defines arc blocks, within the minimum and maximum radius. Otherwise they are written as line segments. (Source: post-processor editing page above)
- **Output format:** set entirely by the post-processor (G-code dialects, HPGL variants and others), including the file extension and units.

### 6.5 Sending to the machine
Sources: [F]vtransfer/index.html, https://www.vectric.com/upgrade/vcarve/, Aspire V13 What's New

- **Up to V12.5:** no built-in machine control.
  - "Output direct to machine" hands the file to a vendor driver or control program.
  - VTransfer, a separate Vectric helper app, streams to some Grbl machines over USB. It offers jog, home, origin setting, a touch plate and feed override where supported.
  - VTransfer limits:
    - It doesn't set or check controller parameters.
    - Aborting resets the controller, so the machine must be re-homed.
    - Feed changes are slow to take effect.
    - The spindle may need to be started by hand.
- **V13 Direct Machine Connection** (Grbl, grblHAL, FluidNC, over USB or network):
  - Guided setup.
  - A 4-step pre-cut checklist: machine, stock, sheet, Z/tool.
  - Preview Toolpath Bounds traces the job's outline at Safe Z.
  - Feed and spindle override from 10% to 200%; pause, resume, abort.
  - A floating jog pad; "drive machine to here".
  - Live position.

### 6.6 Gadgets (scripting) and AI
Sources: [F]gadgets/index.html, https://www.vectric.com/products/vcarve/

- **Gadgets:**
  - Lua add-ons, with a Vectric SDK. Vectric gives no programming support.
  - Installed from the Gadgets menu into a Gadgets folder.
  - Ctrl+F-key shortcuts.
  - V13: a Gadget Marketplace.
- **V13 AI integration (Pro):** an MCP server lets an external AI assistant drive design, job setup, tool choice and toolpaths. Vectric advises reviewing the agent's work before cutting.

---

## 7. Rotary, tiling, two-sided and fixtures

### 7.1 Rotary and wrapping
Sources: user guide chapters 08–11 (https://docs.vectric.com/docs/V12.5/VCarvePro/ENU/Help/page/user-guide/index.html), [F]Job%20Setup%20Rotary/index.html, [F]material-setup-rotary/index.html, [F]create-rounding-toolpath/index.html

- **Design surface:** the cylinder is unrolled into a flat 2D area. Along X, X is the length and Y the circumference; the top and bottom edges are the same seam ("wrapped boundaries").
- **Helper vectors** on hidden layers:
  - sweep rails
  - a bounding box for machining the whole surface
- **Z zero at the axis is recommended.** It stays stable despite uneven stock or chuck errors, and suits controllers that scale rotary feed by radius.
- **Wrapping is done by the post-processor:**
  - Flat XYZ moves become angles on the A axis, using the wrap settings and inverse-time feed.
  - Special rotary posts are needed.
- **Views:** flat or wrapped (Auto-Wrapping). The preview can run flat and then show the wrapped result.
- **Spirals:** draw an angled line whose length is the number of turns × the circumference, then use Copy Along Vectors.
- **Cut-outs:** lengthen the blank and leave tabs. Depths use formulas such as "z-0.25", where z is the radius.
- **Stock advice:**
  - The blank must be truly round (use the rounding gadget otherwise).
  - Leave length for the chuck, tailstock and tabs.
  - Put the thicker end near the motor.
- **3D models in rotary jobs:** set the job to rotary before importing. The orientation tool differs for rotary (V12.5 adds an orientation gizmo).
- **Rotary 3D:** roughing and finishing toolpaths work on rotary models. Indexed 4-axis is not described.

### 7.2 Tiling large jobs
Source: [F]toolpath-tiling-manager/index.html (summary in 3.18). Feed-through modes are for long parts on short beds.

### 7.3 Two-sided jobs
Sources: [F]Job%20Setup%20Double/index.html, [F]view-toolbar/index.html, [F]toolpath-list/index.html, [F]Nest%20Parts/index.html, [F]Preview%20Toolpaths/index.html, [F]edit-menu/index.html

- **Setup:** one project file holds top and bottom sides. The flip axis is chosen at setup.
- **Editing:** switch the active side from the toolbar or with Edit > Swap Sides. Multi Sided View shows the other side's vectors faded.
- **Toolpaths:** each side has its own Z zero and toolpath list. Toolpaths can be copied or moved to the other side (V12.5).
- **Nesting and preview:** two-sided nesting; "Preview All Sides".
- **Job sheets** for both sides; V13 creates them in one step.
- **Registration / fixtures:** the help pages read do not describe dowel pins or registration holes. Alignment relies on the datum choice (the centre is common), the flip axis, and "zero off same side". The user draws pin holes and drills them with ordinary drilling or profile toolpaths. The forum threads on this topic were not reachable.

---

## 8. File formats
Sources: [F]file-types/index.html, [F]import-vectors/index.html, [F]import-bitmap/index.html, [F]file-menu/index.html, [F]sketchup-files/index.html (TOC), [F]uiPdfExportDialog/index.html (TOC), https://www.vectric.com/products/vcarve/

| Kind | In | Out |
|---|---|---|
| Project | CRV (VCarve), CRVT template; can open Aspire CRV3D/CRVT3D 2D data | CRV, CRVT (Save As Template), "Increment and Save" |
| Vectors | DXF, DWG, EPS, AI, PDF (each page on its own layer), SVG, PLT, SKP (as 2D) | EPS, DXF (keeps layers), AI, SVG, PDF: selected vectors, or all visible if nothing is selected |
| Bitmaps | BMP, JPG/JPEG, GIF, TIF, PNG, WebP (V12.5) | Preview image: BMP, PNG, JPG, GIF; shaded 3D image; print |
| 3D | V3M (unlimited), plus one external mesh: STL, OBJ, 3DS, SKP, 3D-mesh DXF, VRML, 3DM; oriented and scaled at import; re-import via the component tree | none documented |
| Toolpaths | PhotoVCarve (.PVC), Cut3D (.V3D), Vectric 3D Machinist files (.V3M toolpath files, user guide ch. 14) | Any format the post defines; job sheet (HTML); tool database export; document variables (text) |
| Data | CSV/text for Plate Production; cabinet software files (AMM add-on) | V13: HTML sheet printouts |

---

## 9. Workflows, safety features and opportunities

### 9.1 The 20 most important workflows

Beginner:
1. **First run:** use the Kickstarter wizard to pick a machine package (post + starter feeds), or set it up by hand. Check that the units and axis orientation match the controller.
2. **New job:** set the size, thickness, Z zero (surface or bed) and XY datum. Then check Material Setup (Safe Z, Home).
3. **Simple sign:** text in a box or text on an arc, then a V-Carve toolpath, preview, and save with the post.
4. **Cut out a part:** draw or import, then Profile outside with tabs, a ramp and a separate last pass. Preview, then save.
5. **Pocket:** offset or raster strategy, a profile pass, and optionally a large plus a small tool.
6. **Drilling:** holes from circles, with peck drilling and dwell.
7. **Import a DXF/SVG** from other CAD, run the Vector Validator, and join open vectors before toolpathing.
8. **Trace a logo** from a bitmap, clean it up with curve fitting and node editing, then V-carve it.
9. **Use the preview** to check depth, look and the time estimate before cutting. Save the job sheet for the shop.
10. **Flat-bottom V-carving** with a flat depth and an end-mill clearance tool.

Professional:
11. **Sheet goods:** true-shape nesting across several sheets, dog-bone or T-bone fillets for joints, tabs, merged toolpaths, and output per sheet with an ATC.
12. **Production:** toolpath templates with vector selectors and layers, recalculated on new designs. Job templates for repeat stock.
13. **Batch signs:** Plate Production from a CSV with counters.
14. **Repeat parts:** Array Copy Toolpath with "minimize tool changes".
15. **VCarve inlays:** pocket and plug from one setup, glue gap, surface clearance, plug on a separate sheet.
16. **Two-sided parts:** flip axis, separate Z zero per side, multi-sided view, preview of both sides, registration by datum.
17. **Rotary:** columns with fluting and coves via the gadget, spirals, rounding square stock, wrapped posts.
18. **3D import:** one STL model, roughing (Z-level), finishing with rest machining, and 2D or 2.5D toolpaths projected onto the model.
19. **Oversize jobs:** tiling with overlap, or feed-through strips.
20. **Custom machines:** customise a post (arcs, ATC, laser jet blocks, keep-out rapids), pin its version, and add machine acceleration for realistic time estimates.

### 9.2 Safety and error-prevention features (documented)
- Separate clearance height (Z1) and rapid-plunge height (Z2). Home and park position.
- Keep-out zones around clamps; rapids are routed around them. Crossings only raise a warning.
- Toolpath depth check; intersection checks; the vector validator.
- Warnings on impossible fillets or offsets; last-pass allowance warning; moulding height check.
- Tool tip kept inside the machining boundary for 3D work.
- Material-removal preview with the tool drawn to scale; step and run-to-retract playback.
- Projected toolpaths never go below the bottom of the material.
- ATC checks for duplicate tool numbers and missing ATC support.
- Pinned post versions; a changelog per post.
- V13:
  - a pre-cut checklist
  - a trace of the toolpath outline at Safe Z
  - feed and spindle overrides, pause and abort
  - a model position check
  - advice to review AI agent work before cutting

### 9.3 Gaps and pain points an original competitor could do better

The official forum threads were not reachable. So the items below rest on what the official documentation itself admits or leaves out, and they are our analysis.

- **Simulation fidelity:**
  - The preview removes material by tool shape only. No holder, shank or spindle collision check is documented, and there is no machine envelope or travel-limit check.
  - Rotary preview is admitted to be approximate (holes look oval).
  - Opportunity: a true 4-axis simulation, holder collision checks, and gouge and limit checks against the machine's real work area. VCarve's machine definition has no work-area size.
- **Time estimates:**
  - The docs suggest calibrating with a "scale factor" against real runs and admit the controller's own estimate may be better. Acceleration-aware estimates only arrived in V12.5.
  - Opportunity: accurate estimates from look-ahead, kinematics and arc handling, learned automatically from logs of real runs.
- **Feeds and speeds help:**
  - The database only shows chip load after the fact. The starter data in machine packages must be checked by hand. Nothing recommends or optimises values per material and tool.
  - Opportunity: a guided calculator (chip load to RPM and feed, chip thinning on small stepovers, pass depth limits by machine stiffness), warnings when values are unsafe, and data per material out of the box.
- **Safety checks:**
  - Keep-out zones only warn.
  - Clamps must be drawn by hand.
  - No check that the tool's cutting length covers the cut depth, except the chamfer overcut note.
  - No check that the toolpath fits the machine's travel.
  - Z zero errors (surface vs bed) are left to the operator.
  - Opportunity: blocking checks (cut depth beyond flute length, cutting into the bed or past the stock, crossing a fixture) and fixture models from a library.
- **Machine connection:**
  - Before V13, sending files needed a separate program (VTransfer, Grbl only) or vendor software.
  - V13 adds Grbl, grblHAL and FluidNC only, and no other controllers (LinuxCNC, Mach, Masso and others).
  - Opportunity: broader built-in control, a probing and touch-plate workflow, tool-length handling, job recovery, a camera view, and a closed loop of real run data feeding back into time and feed estimates.
- **Two-sided and fixtures:**
  - No documented registration-pin or dowel workflow.
  - Opportunity: an automatic flip-jig and dowel-hole generator, with a check of alignment error.
- **Toolpaths go stale:**
  - Toolpaths don't update automatically when vectors change; the user must remember to recalculate. V12.5 at least flags them.
  - Inlay pocket and plug stop being linked after creation.
  - Opportunity: associative toolpaths that update live, and linked inlay pairs.
- **3D limits:** VCarve Pro accepts only one external 3D model and has no modelling. Mid-tier users need Aspire for anything more.
- **Post-processor authoring:**
  - Editing is done in a text editor, and errors only appear after a restart.
  - Opportunity: a visual post editor with live G-code preview and test runs on sample toolpaths.
- **Vector validation:** only zero-length spans can be fixed automatically. Opportunity: automatic repair of overlaps, open shapes and duplicates.
- **Platform:** Windows only, per vectric.com. Opportunity: cross-platform or web.
- **Scripting:** Lua gadgets are unsupported and "less polished". Opportunity: a documented, supported API.

---

*Pages read: 117 official pages, fetched 2026-12-18. 3 more were refused (2 forum.vectric.com threads and the keyboard-shortcuts help page). TOC entries marked "(TOC)" were seen only as links on the index page and not opened.*
