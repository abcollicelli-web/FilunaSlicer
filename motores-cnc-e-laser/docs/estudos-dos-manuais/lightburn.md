# LightBurn 2.x: functional inventory (from official documentation)

Purpose: a list of what LightBurn does and how each function behaves, so a team can design its own original laser module. Everything below is a summary in our own words. No code, text, icons or visual style are copied. Setting names are quoted only as short labels.

- Documentation version read: the "latest" docs at docs.lightburnsoftware.com, which currently describe **LightBurn 2.2** (2.0 and 2.1 features are folded in).
- Base URL used below: `https://docs.lightburnsoftware.com/latest/`. Each section lists the full page URLs it came from.
- Read on 2026-12-18. About 125 official doc pages and 8 official forum threads were read. One page (Color Palette reference) could not be fetched.
- Marked **[forum]**: user reports from forum.lightburnsoftware.com, not the docs.
- Marked **[analysis]**: our own reading of the docs, not a LightBurn statement.

---

## 0. Product overview

- Desktop design and laser-control program. The docs read cover Windows and macOS (native ARM builds since 2.2); other platforms were not checked. It handles design, layer/cut settings, path planning, preview, machine control, and machine-file export in one app.
- Two license tiers. **Core** covers GCode devices. **Pro** adds DSP (Ruida, Trocen, TopWisdom and others), Galvo, and True Nest. Section 9 has details.
- Laser families it treats differently: **gantry GCode** (diode, small CO2), **gantry DSP** (CO2 with Ruida-type controllers), and **galvo** (fiber, MOPA, UV, CO2 galvo). Many settings appear or hide depending on the family.
- Sources: https://docs.lightburnsoftware.com/latest/Licensing/LicenseFAQ/ , https://docs.lightburnsoftware.com/latest/NewFeatures/

---

## 1. Main windows, panels and toolbars

### 1.1 Default layout
Source: https://docs.lightburnsoftware.com/latest/GetStarted/UITour/ , https://docs.lightburnsoftware.com/latest/Reference/UI/WindowMenu/

- **Menus** run along the top: File, Edit, Tools, Arrange, Laser Tools, Window, Web Tools, Language, Help.
- The **Main toolbar** (open, import, save, clipboard, zoom and pan) and the **Arrange toolbar** sit below the menus.
- The **Numeric Edits** and **Text Options** toolbars sit just above the canvas.
- The **Creation toolbar** (vertical, left side) holds select, draw, text and edit nodes. The **Modifiers toolbar** beside it holds booleans, arrays and the like.
- The **Workspace** (central canvas) has a grid sized to the machine's work area.
- The **Color Palette** sits along the bottom. Colors mean *operations/layers*, not print colors: 29 layer colors plus 2 tool layers.
- The **Cuts / Layers** panel is at the upper right. The **Laser** panel is at the lower right, with tabs for Move, Console, Library, Camera and others.
- The **Status bar** is at the bottom left.
- The Window menu lists 19 dockable windows: Art Library, Arrange (normal and long), Modifiers, Camera Control, Console, Cuts/Layers, Color Palette, Docking, File List, Laser, Material Library, Main, Modes, Move, Numeric Edits, Shape Properties, Text Options, Tools, and Variable Text. It also has Reset to Default Layout, Preview, Zoom, View Style, and Toggle Side Panels.

### 1.2 Workspace / Edit window
Sources: https://docs.lightburnsoftware.com/latest/Reference/UI/Workspace/ , https://docs.lightburnsoftware.com/latest/Reference/ViewStyle/ , https://docs.lightburnsoftware.com/latest/Reference/TransformControls/ , https://docs.lightburnsoftware.com/latest/Reference/Selection/ , https://docs.lightburnsoftware.com/latest/Reference/Snapping/

- The grid and border are sized from Device Settings (width and height). The background can be light or dark, or a camera overlay can sit behind the grid. Users can also draw the stock on a Tool layer.
- **View styles:**
  - **Filled** draws Fill-layer shapes as solid. It can hide duplicate shapes and is slower.
  - **Wireframe** draws outlines only and is fast.
  - **Edge quality** can be Smooth or Coarse.
  - None of these change the output.
- **Transform handles:** the center square moves the selection, corners scale proportionally, edge handles scale one axis, curved corner handles rotate (Shift snaps to 15°, Ctrl/Cmd to 5°), and small handles shear.
  - Global toggles at the bottom left can disable Move, Size, Rotate or Shear.
  - Pressing Esc mid-drag cancels the change.
  - Arrow keys nudge by 5 mm by default, with modifiers for 1, 20 and 0.1 mm.
- **Selection:**
  - Dragging right draws a red box that selects only objects fully inside it (enclosing). Dragging left draws a green box that also selects objects it touches (crossing).
  - Shift adds, Ctrl/Cmd toggles, and Ctrl+Shift removes from the selection. Tab and Shift+Tab cycle through objects in creation order.
  - Special selections: open shapes, open shapes on Fill layers, all on the current layer, contained shapes, shapes smaller than the selection, and circles by size range.
- **Snapping:**
  - Object snap targets are nodes, midpoints, centers, intersections, and points along a line. Grid snap is also available.
  - Snap distances are set in pixels. Alt while dragging makes snapping stronger and shows alignment guides. Ctrl temporarily toggles snapping.
  - Automatic guidelines appear while dragging.

### 1.3 Numeric Edits toolbar
Source: https://docs.lightburnsoftware.com/latest/Reference/NumericEditsToolbar/

- A 9-dot anchor sets the reference point for position, the anchor for resizing, and the pivot for rotation.
- **XPos/YPos** set position. **Width/Height** take absolute values or percent fields, with a proportion lock. **Rotate** is in degrees.
- A units toggle switches between mm and inches.
- Fields accept **math expressions** and **unit suffixes** (in, mm, cm) and convert them to the current unit.

### 1.4 Status bar
Source: https://docs.lightburnsoftware.com/latest/Reference/UI/StatusBar/

- Shows the live cursor X/Y.
- Shows tool status: the selection's bounding box and object count, or the line length while drawing.
- Shows notifications, including connection state such as "Waiting for connection" on galvos.
- Shows an indicator for active modes: Rotary, Print and Cut, or Cylinder Correction.

### 1.5 Cuts / Layers window
Source: https://docs.lightburnsoftware.com/latest/Reference/CutsLayersWindow/

- **Columns:**
  - Layer number/name and color.
  - **Mode** (Line, Fill or Offset Fill). Image layers are locked to Image mode. Layers with sub-layers show "Multi".
  - **Spd/Pwr**, editable inline.
  - **Output**: whether the layer is included in Preview, Start, Send and machine-file saves. Disabled layers appear faded.
  - **Show** (visibility) and **Air** (air assist per layer, gantry only).
- **Quick fields** under the list: Pass count, Speed, Power Max, and Interval (Fill and Offset Fill). Power Min appears for DSP lasers and for grayscale images. Frequency appears for galvos, and Q-Pulse for MOPA and UV.
- **Right-click on a column header** bulk-toggles or inverts Output, Show and Air, and offers **Sort Cuts Last**. That sort runs stronger settings first and moves Line layers to the end, so engraving happens before cutting.
- **Right-click on a layer** can disable or hide that layer, disable or hide all others, select its shapes, or flash its contents. Shift+left-click selects every object on the layer. Double-click opens the Cut Settings Editor.
- Layers run top to bottom. Users reorder them by dragging or with the up/down arrows.
- **Copy/Paste** copies cut settings between layers. **Delete** removes a layer and all its objects; Shift skips the confirmation.

### 1.6 Laser window (job control hub)
Source: https://docs.lightburnsoftware.com/latest/Reference/LaserWindow/

- **Job control:**
  - **Start** runs the job. Galvos open the framing window first unless that is disabled.
  - **Pause/Resume** and **Stop** (Ctrl+Break also stops).
  - **Send** (DSP only) uploads a named file to the controller. Shift+Send uploads and then starts.
- **Framing:**
  - Two Frame buttons: a **bounding-box** frame and a **rubber-band** frame that hugs the artwork's convex outline.
  - Frame speed comes from the Move window.
  - Two related device options: "Frame continuously" and "Laser on when framing". Shift+Frame turns the laser on temporarily.
- **Files:** **Save machine file** (GCode, RD, OUT or UD5, depending on the controller) and **Run machine file**.
- **Positioning:**
  - **Home** and **Go to Origin** (the user origin).
  - **Start From** mode and a **Job Origin** 9-dot selector.
  - **Cut Selected Graphics** and **Use Selection Origin**.
  - **Show Last Position**: a crosshair at the last reported head position. It does not update live during a job.
- **Optional toggles:** Enable Rotary, Enable Cylinder Correction (galvo), Enable Red Light (galvo).
- **Optimization Settings** button.
- **Devices** button, which opens the device list; right-click resets the USB connection. Also a device dropdown, a serial port dropdown, and a status readout (Disconnected, Ready, Busy with progress bar and remaining time, or Framing).

### 1.7 Move window (jog panel)
Source: https://docs.lightburnsoftware.com/latest/Reference/MoveWindow/

- **Get Position** reads X, Y, Z and U from the controller. **Move to Position** takes X/Y values and a Go button.
- **Saved Positions** with a manager (named, optionally including Z).
- **Jogging:**
  - XY arrows around Home, Z arrows, and rotary A-axis arrows in degrees.
  - Distance and Speed fields. Speed also drives framing and Position Laser.
  - **Continuous Jog** (GRBL $J). Keyboard and numpad jogging.
  - "Move from machine zero" makes the distance an absolute target instead of a relative move.
- **Set Origin** and **Clear Origin** (user origin), and **Set Finish Position**.
- **Focus Z** (autofocus, on supported machines).
- **Fire** button with a power field, for low-power positioning on diode lasers only.
- **Live job overrides** (GCode): Adjust Speed and Adjust Power as a percentage, plus Reset. Changing speed also scales power.
- Ruida hides Set Origin, Clear Origin and Finish Position because the controller handles them. EZCad2 has no Move window, and EZCad3 and BSL use a dedicated galvo Move window (section 4.9).

### 1.8 Console and Macros
Sources: https://docs.lightburnsoftware.com/latest/Reference/ConsoleWindow/ , https://docs.lightburnsoftware.com/latest/Reference/MacrosWindow/

- **Console** works on GCode lasers only.
  - Shows controller traffic. The "Show All" toggle adds jog and fire chatter.
  - Users can type raw commands: firmware info, settings dump, offsets, status, alarm unlock, editing a single setting, and resets. The docs warn that resets can wipe calibration.
- **Macros** (moved out of the console in 2.0):
  - Unlimited buttons, each holding stored commands.
  - Since 2.2 each macro can have a keyboard shortcut. Conflicting shortcuts are cleared with a warning.
  - A manage dialog adds, edits, deletes and reorders macros.

### 1.9 File List window (DSP)
Source: https://docs.lightburnsoftware.com/latest/Reference/FileListWindow/

- Browses files stored on the controller, with Refresh, Start, Upload, Delete and Delete All.
- **Calc Time** asks a Ruida controller for a run-time estimate.

### 1.10 Shape Properties window
Source: https://docs.lightburnsoftware.com/latest/Reference/ShapeProperties/

- **All shapes:** Cut Order Priority (lower numbers run first; needs "Order by Priority"), Power Scale (percent between Min and Max power), and Locked.
- **Image:** Gamma, Contrast, Brightness, Enhance, Enhance Radius, Enhance Amount, Enhance Denoise.
- **Rectangle:** W, H and Corner Radius. A negative radius notches the corners.
- **Ellipse:** W and H. **Polygon:** W, H and Sides.
- **Text:** Max Width, Squeeze, and Ignore Empty Vars (for variable text).

### 1.11 Preview window
Source: https://docs.lightburnsoftware.com/latest/Reference/Preview/

- Simulates the exact output. Cut moves are drawn black and travel moves red. A green border shows the machine work area.
- A **time slider** scrubs through the cut order.
- **Totals:** cut distance and time, rapid distance and time, and total estimated time. Accuracy depends on the Additional Settings tab (section 4.5).
- **Display-only options:**
  - Playback speed from 0.1x to 40x real time.
  - Show traversal moves.
  - **Shade according to power**, for grayscale images, power scaling and ramps.
  - **Invert**, for materials that mark light, such as slate.
  - Show legend.
- **Start Here** starts the job from the slider position, which helps resume an interrupted job.
- **Save Image** exports the preview. **Play** animates the job.

### 1.12 Other windows
- **Art Library** stores reusable art: text, shapes, paths and images, but not cut settings.
  - Several library files can be loaded at once.
  - Users add art by importing a file or the current selection, and drag thumbnails into the project. Drag copies between libraries; Shift+drag moves.
  - https://docs.lightburnsoftware.com/latest/Reference/ArtLibrary/
- **Pages window** (new in 2.2): several pages in one project, each with its own shapes, while cut settings are shared across pages.
  - Add, duplicate, delete and rename pages. Nesting can create pages automatically.
  - https://docs.lightburnsoftware.com/latest/Reference/Pages/
- **Modes toolbar:** gantry lasers show Rotary, Print and Cut, and Split Marking. Galvos show Rotary, Cylinder Correction, and Split Marking. https://docs.lightburnsoftware.com/latest/Reference/UI/ModesToolbar/
- **Web Tools menu:** embedded third-party design sites (Cuttle, My Laser Tools) that can import into the workspace.
  - User-defined web tools take a name, URL, category, allowed domains and user agent.
  - A third-party notice must be acknowledged first.
  - https://docs.lightburnsoftware.com/latest/Reference/UI/WebTools/

### 1.13 Menus (complete item lists)
- **File:**
  - New, New Window, Recent Projects (24), Open, Import, Show Notes, Save, Save As.
  - Save Machine Files, Export (AI, SVG or DXF).
  - Preferences: import, export, open folder (keeps 50 backups), load backup, Edit Hotkeys.
  - Bundles (.lbzip): import and export settings, devices and libraries.
  - Print (black only, or keep colors), Save Processed Bitmap, Save Background Capture, Exit.
  - https://docs.lightburnsoftware.com/latest/Reference/UI/FileMenu/
- **Edit:**
  - Undo, Redo, Select All, Invert Selection, Cut, Copy, Duplicate, Paste, Paste in Place, Delete.
  - Convert to Path, Convert to Bitmap, **Generate Path From Cut**.
  - Close Path (0.5 mm gap), Close Selected Paths With Tolerance, Auto-Join (0.05 mm).
  - Optimize Selected Shapes, Delete Duplicates, Reverse Shape Direction.
  - The selection helpers listed in 1.2, Image Options (Refresh, Replace, Replace to Fit), and Settings.
  - https://docs.lightburnsoftware.com/latest/Reference/UI/EditMenu/
- **Tools:**
  - Select, Draw Lines, Draw Shape (Rectangle, Ellipse, Triangle, Pentagon, Polygon, Octagon, Star, Dual Star).
  - Edit Nodes, Trim Shapes, Add Tabs, Edit Text, Position Laser, Measure, Create Bar Code.
  - Offset Shapes, Weld, Boolean Union, Subtract and Intersection, Boolean Assistant, Cut Shapes.
  - Adjust Image, Trace Image, Multi-File Trace (Labs), Apply Path to Text, Apply Mask, Crop Image.
  - Resize Slots, Warp (4 points), Deform (16 points), Generate Tangent Circle.
  - https://docs.lightburnsoftware.com/latest/Reference/UI/ToolsMenu/
- **Arrange:**
  - Group, Ungroup, Auto-Group.
  - Flip H/V, Mirror Across Line, Rotate 90° either way, Two-Point Rotate/Scale.
  - Align, Distribute, Move Together, Nesting, SVGNest (external), Dock.
  - Move Selected Objects (workspace corners or center, or the head's position), Move Laser to Selection, Jog Laser.
  - Grid Array, Circular Array, Copy Along Path, Rubber-Band Outline, Break Apart, Push in Draw Order, Lock/Unlock.
  - https://docs.lightburnsoftware.com/latest/Reference/UI/ArrangeMenu/
- **Laser Tools:**
  - Print and Cut, Manage Cameras, Rotary Setup, Cylinder Correction, Repeat Marking.
  - Focus Test, Interval Test, Material Test, Center Finder, Taper Warp, Calibrate Galvo Lens.
  - Manage Devices, Device Settings, Machine Settings.
  - Items depend on the laser type.
  - https://docs.lightburnsoftware.com/latest/Reference/UI/LaserToolsMenu/

---

## 2. Layer / operation modes and cut settings

### 2.1 Concept
Sources: https://docs.lightburnsoftware.com/latest/Explainers/LayerModes/ , https://docs.lightburnsoftware.com/latest/Reference/CutSettingsEditor/SharedSettings/

- Each color is a layer, and each layer holds one mode and its settings. Users assign objects to a layer by clicking a palette color.
- **Tool layers** (T1, T2) are never output. They hold guides, masks and registration marks.
- **Modes:**
  - **Line** traces outlines. Cut or score depends only on speed and power.
  - **Fill** raster-scans the inside of closed shapes. Nested shapes on the same layer fill only the area between them (even-odd). Overlaps across different layers are engraved twice.
  - **Offset Fill** draws concentric inward contours. It suits hollow designs, is heavy to compute, and can hang on complex art.
  - **Image** raster-engraves bitmaps with a dither or grayscale mode.
- The old **"Fill+Line"** mode was replaced by **Sub-layers** (2.7).

### 2.2 Main / shared settings (all modes)
Source: https://docs.lightburnsoftware.com/latest/Reference/CutSettingsEditor/SharedSettings/

- **Name** of the layer.
- **Output** on or off.
- **Speed**, the maximum speed. On Ruida, a "Default Speed" switch uses the value on the controller panel instead.
- **Max Power.** On GRBL in variable power mode, power scales with actual speed and reaches the maximum only at full speed.
- **Min Power** (DSP, or grayscale images): the power used at slow points such as corners and line ends. Raise it if corners don't cut through; lower it if they scorch.
- On Ruida, a "Default Power" switch uses the controller's values.
- **Constant Power Mode** (GRBL only): M3 instead of the default M4.
- **Air Assist** on or off. GCode devices choose M7 or M8 in Device Settings.
- **Mode** dropdown.
- **Number of passes**, **Z offset**, and **Z step per pass** are set on each mode's tab (below).

### 2.3 Line mode
Source: https://docs.lightburnsoftware.com/latest/Reference/CutSettingsEditor/LineMode/

- **Common:**
  - Passes, Z Offset, Z step per pass.
  - **Kerf Offset**: grows (+) or shrinks (−) closed shapes to compensate for kerf, without editing the art.
  - **Perforation**: alternating Cut and Skip lengths, for dashed, fold or stitch lines.
  - **Tabs/Bridges**: see 3.8.
- **Advanced** (not on galvos):
  - **Start/End pause** in ms. An optional "cut through" setting keeps the beam on at a set power during the pause to pierce.
  - **Overcut**: extends closed shapes past their end on the final pass.
  - **Override PWM frequency** (Ruida, RF tubes).
  - **PPI** (pulses per inch, Trocen only).
  - **Lead-In / Lead-Out**: angle (+ outside, − inside), length, and style (line or arc). Placement follows each shape's start point.
  - **Dot mode** (Ruida): time and spacing.
  - **U offset** (Ruida, per layer).
- Line-mode **wobble** is galvo-only (2.6).

### 2.4 Fill mode
Source: https://docs.lightburnsoftware.com/latest/Reference/CutSettingsEditor/FillMode/

- **Common:**
  - **Bi-directional** scanning, or one direction only.
  - **Cross-Hatch**: a second pass at 90°.
  - **Overscanning** as a percentage of speed (GCode only; DSP overscans automatically, galvos use delays instead).
  - **Line Interval** or **LPI**.
  - **Scan Angle**: 0 is horizontal, 90 vertical. On DSP, angles other than multiples of 90° are emulated and slower.
  - Passes, Z offset, Z step.
  - **Fill Grouping**: all shapes at once, groups together, or shapes individually.
- **Advanced:**
  - **Ramp Length**: power slopes at the edges, for stamps. **Ramp Outer Edge** extends the slope outward.
  - **Flood Fill**: reorders scanlines to avoid sweeping across empty space. It may split shapes, and on galvos it appears in the Common tab.
  - Override PWM (Ruida), PPI (Trocen), U offset (Ruida).

### 2.5 Image mode
Source: https://docs.lightburnsoftware.com/latest/Reference/CutSettingsEditor/ImageMode/

- **Image processing modes:**
  - **Threshold**: black and white by brightness.
  - **Ordered**: dot-grid dither.
  - **Atkinson**: error diffusion that keeps detail but weakens extreme tones.
  - **Dither**: smooth error diffusion.
  - **Stucki**: fast, smooth shading; weaker midtones. It is the default for image layers.
  - **Jarvis**: the best general photo mode; slower.
  - **Newsprint**: spots sized by darkness.
  - **Halftone**: parameters are Cells per Inch and Halftone Angle.
  - **Sketch**: engraves only edges.
  - **Grayscale**: power varies between Min and Max. Not for UV lasers.
  - **3D Sliced**: galvo only (2.6).
- **Scan and output settings:**
  - Bi-directional, **Negative Image**, Overscan (GCode), Line Interval or **DPI**.
  - **Dot Width Correction**: shortens each scan run by about half the beam width.
  - Scan angle, and **Angle Increment** (rotates the angle on each pass).
  - Z offset, passes, **Ramp Length** (Threshold mode only).
  - **Pass-Through**: sends a pre-processed image without resampling; the interval comes from the image size.
  - Fill Grouping, Override PWM, U offset.
- Image adjustments live in **Adjust Image** (3.10) and **Shape Properties** (1.10).

### 2.6 Galvo-specific settings
Source: https://docs.lightburnsoftware.com/latest/Reference/CutSettingsEditor/GalvoSpecificCutSettings/ , https://docs.lightburnsoftware.com/latest/Explainers/EZCADHatchQuickTranslation/

- **Pulse settings:**
  - **Frequency** (kHz).
  - **Q-Pulse width** (ns), for MOPA and UV. On UV it works with frequency to set power.
  - **Global Passes** repeats all sub-layers in sequence.
  - **Use Laser 2** routes the layer to a second source.
- **Wobble**: small circles along the path, set by step and size, to widen and deepen cuts.
- **Angle Increment** changes the scan angle per pass within a job. **Auto-Rotate** changes the starting angle on each job run and has a Reset Count. Both are Fill only.
- **Dot Width Adjust** (Fill and Image).
- **3D Sliced Image** engraves a depth map one slice per pass; darker pixels go deeper.
  - 16-bit maps are supported since 2.1.
  - Optional cleanup passes have tighter spacing, higher frequency and lower power. They can run every N passes and over the whole image.
- **Timings**, which can override the device defaults per layer:
  - Jump speed, minimum and maximum jump delay, and jump distance limit.
  - Laser-On, Laser-Off, End and Polygon delays (TC).
  - Pause before and after each sub-layer.
- **EZCAD mapping:**
  - Mark contour: a Line sub-layer plus a Fill sub-layer.
  - Hatch 1, 2 and 3: sub-layers.
  - Ring hatch: Offset Fill.
  - Snake hatch: Flood Fill.
  - Auto-rotate hatch: Angle Increment.

### 2.7 Sub-layers
Source: https://docs.lightburnsoftware.com/latest/Reference/CutSettingsEditor/SubLayers/

- Several complete cut-setting sets apply to the same geometry, up to **11 per layer**.
- Sub-layers run left to right. Each has its own Output toggle and name, and users reorder them by dragging tabs. The add button uses the defaults, and duplicate copies the current tab.
- Each sub-layer can have its own mode and settings, including galvo settings.
- Old Fill+Line files convert to sub-layers automatically.

### 2.8 Default layer settings
Source: https://docs.lightburnsoftware.com/latest/Reference/CutSettingsEditor/WorkingWithDefaults/

- A layer remembers the last settings used for its color, and each device profile stores its own per-color defaults.
- Buttons: **Make Default**, **Reset to Default** (Shift resets to the factory default), and **Make Default for All**.
- The factory default is Line mode, 100 mm/s, 20% power. Fill gets a 0.1 mm interval and "fill all at once". Image gets Stucki.

### 2.9 Dual laser (two tubes or heads, DSP)
Source: https://docs.lightburnsoftware.com/latest/Reference/DualLaserControl/

- Per-layer switches choose Laser 1 and/or Laser 2, each with its own power.
- An "only one at a time" option prevents both tubes firing together.
- A Laser 2 offset aligns a second head. Dual heads on the same layer produce two copies at once.

---

## 3. Drawing and editing tools

### 3.1 Primitive shapes
Source: https://docs.lightburnsoftware.com/latest/Reference/PrimaryShapes/

- Rectangle, Ellipse, Triangle, Pentagon, Polygon (hexagon by default), Octagon, Star, and Dual-Radius Star.
- Modifiers: Ctrl draws from the center, and Shift makes the shape regular (square, circle, equal sides).
- Shapes stay **parametric**:
  - Rectangles keep a corner radius; Ctrl+drag the handle, and a reverse radius bites into the corner.
  - Polygons keep a side count; Ctrl+drag the handle.
  - Stars keep points, bulge (0 to 1), and ratio (two ratios for dual stars).
- Converting to a path makes the shape editable node by node but removes its parameters.

### 3.2 Draw Lines (pen tool)
Source: https://docs.lightburnsoftware.com/latest/Reference/DrawLines/

- Each click adds a corner node.
- Curves come either auto-smoothed (toggle with S) or controlled by click-dragging the handles.
- Clicking the start node closes the shape. Clicking an open endpoint continues that path, and touching endpoints auto-join.
- Shift constrains to 0°, 45° and 90°. Ctrl disables auto-join. Alt increases snap distance.
- The status bar shows dx, dy, segment length, and the angle between segments.

### 3.3 Text
Source: https://docs.lightburnsoftware.com/latest/Reference/Text/

- Click and type. Enter adds a line, and Esc finishes.
- **Text Options:**
  - Font, Height, HSpace (character spacing, %), VSpace (line spacing, %).
  - Align X and Align Y.
  - Bold, Italic, Upper Case.
  - **Welded** merges overlapping glyphs, useful for script fonts.
  - **Distort** controls whether glyphs bend when the text is curved.
  - Right-to-left support.
  - Text Mode and Offset (for variable text).
- **Bend**: drag a handle to wrap text on an arc; double-click the handle to remove the curve.
- **Fonts:**
  - System fonts, plus **SHX single-line fonts** from a configured folder.
  - **Font Manager** (2.1+): search, preview zoom, favorites, recent fonts, and hiding or showing fonts.
- Text is saved with embedded path outlines, so the file opens even without the font. **Convert to Text** restores editing once the font is installed. **Convert to Path** makes the text permanent paths.
- **Apply Path to Text** puts text on any path. Align X and Y control placement, and the text follows when the path is edited.
  - https://docs.lightburnsoftware.com/latest/Reference/ApplyPathToText/

### 3.4 Variable text, serials and CSV merge
Sources: https://docs.lightburnsoftware.com/latest/Reference/VariableText/ , https://docs.lightburnsoftware.com/latest/Reference/VariableText/VariableTextFormatting/

- **Modes:** Normal, Date/Time, Serial Number, Merge/CSV, and Cut Setting.
- **Variable Text window:**
  - **Current**, **Start** and **End** (Current wraps around in both directions), and **Advance By**.
  - **Auto-Advance** steps Current on every Start, Send or machine-file save.
  - Previous, Next and Reset.
  - **Test** shows the evaluated text while the button is held.
  - **Bake** freezes the current output into static text; Shift+Bake bakes only the selection.
  - **Browse** loads a CSV (UTF-8 recommended), and **Clear** unloads it.
- **Per-object Offset** is added to Current, so one sheet of N copies can show N different rows or serials. Batch workflow: set offsets 0 to N−1 and Advance By = N.
- **Grid Array, Circular Array and Copy Along Path** can assign increasing offsets to copies automatically.
- Expressions are evaluated in the output, in Preview, in machine files, and in SVG, DXF and AI exports.
- **Format codes:**
  - **Date/time:** day, ISO week, month, year, 12- or 24-hour time, minutes, seconds, milliseconds, AM/PM, and time zone. Quoted text is printed literally.
  - **Serial:** `d` decimal, `h`/`H` hex, `0` for zero padding. Field width is set by the number of characters, and extra digits are truncated from the left.
  - **CSV:** `%0`, `%1` and so on for columns (zero-indexed).
  - **Cut Setting:** choose a layer, then print its speed, power, minimum power, passes, DPI, interval, laser name, Z offset, Q-pulse or frequency, with or without units. This is useful for self-labeling test cards.
- **Shape Properties for text:** Max Width plus Squeeze (squeeze horizontally or scale uniformly), and Ignore Empty Vars.

### 3.5 Barcodes and QR codes
Source: https://docs.lightburnsoftware.com/latest/Reference/BarCode/

- Drag to size the code, then edit it in a properties dialog with a live preview.
- **2D:** QR (default), Micro QR, Data Matrix, Aztec, Grid Matrix, PDF417 variants, Chinese Sensible.
- **1D:** Code 128, Code 93, Codabar, 2-of-5 variants, Plessey, EAN, UPC-A/E, ISBN, VIN.
- **Vision markers:** AprilTag and ArUco (ID 0 to 1000).
- **Options:**
  - Raw content, with QR helpers for Wi-Fi and contact cards, and a remaining-characters readout.
  - **Variable text evaluation** with an offset, for serialized codes.
  - GS1 control characters, error correction level, human-readable text, EAN/UPC add-on spacing, and forced-square Data Matrix.
- Invalid input shows an X on the canvas.

### 3.6 Node editing and path repair
Sources: https://docs.lightburnsoftware.com/latest/Reference/EditNodes/ , https://docs.lightburnsoftware.com/latest/Reference/OptimizeSelectedShapes/ , https://docs.lightburnsoftware.com/latest/Reference/UI/EditMenu/

- **Edit Nodes hotkeys:**
  - D deletes a node or a segment. I inserts a node, and M inserts one at a midpoint.
  - C makes a node a corner, and S makes it smooth. B breaks the path at a node.
  - L turns a curve into a line, and S turns a line into a curve.
  - A aligns a segment to horizontal, vertical or 45° by rotating the object.
  - T trims a line to the next intersection, and E extends it to the next one.
- Mouse: drag nodes, handles or segments (dragging a straight segment makes it a curve). Dropping one open end onto another joins them. Arrow keys nudge. Shift constrains angles. Nodes snap to other geometry.
- **Trim Shapes** cuts lines back to their intersections. https://docs.lightburnsoftware.com/latest/Reference/TrimShapes/
- **Optimize Selected Shapes** has three switches, each with a tolerance: smooth, fit to lines, and fit to arcs. It previews and shows node counts before and after.
- **Repair tools:** Close Path, Close with Tolerance, Auto-Join, Delete Duplicates, Break Apart, and Reverse Direction.

### 3.7 Booleans, offset, cut and fillet
Sources: https://docs.lightburnsoftware.com/latest/Reference/BooleanTools/ , https://docs.lightburnsoftware.com/latest/Reference/OffsetShapes/ , https://docs.lightburnsoftware.com/latest/Reference/CutShapes/ , https://docs.lightburnsoftware.com/latest/Reference/RadiusFillet/

- **Booleans:**
  - **Union**, **Subtract** (the second selection is removed from the first, so order matters) and **Intersection** work on two items.
  - **Weld** works on any number of items.
  - All require closed vectors and accept no images. A group counts as one shape.
  - Weld can drop content that lies fully inside another shape.
- **Boolean Assistant** previews each operation before applying it. It is the only boolean UI in Beginner Mode.
- **Offset Shapes:**
  - Distance; direction Outward, Inward (closed shapes only) or Both.
  - Corner style Round, Bevel or Sharp.
  - Options: outer shapes only, select results, delete originals, simplify result.
- **Cut Shapes** splits shapes with a closed "cutter" shape, which is consumed.
  - Pieces are grouped as inside and outside.
  - New edges are closed automatically on Fill layers.
  - Images split into two masked copies.
  - Useful for tiling a design larger than the bed.
- **Radius/Fillet** rounds a corner by clicking it. A negative radius makes a concave corner, and clicking a filleted corner removes the fillet.

### 3.8 Tabs and bridges
Source: https://docs.lightburnsoftware.com/latest/Reference/AddTabs/

- **Manual tabs:** click to place a red dot (0.5 mm by default), drag it along the path, double-click to remove it. Line layers only.
- **Automatic tabs** (per layer):
  - Tab Size is the total skipped length per shape.
  - Spacing either evenly (with an optional maximum count) or as a fixed number of tabs per shape.
  - **Tab Cut Power** above 0% pulses across the tab instead of skipping it, which leaves a weaker bridge.
  - Skip Inner Shapes, and Clear Tabs.
- A device-level Tab Pulse Width setting controls the simulated reduced power.

### 3.9 Arrays, arrange and nesting
Sources: https://docs.lightburnsoftware.com/latest/Reference/GridArray/ , https://docs.lightburnsoftware.com/latest/Reference/CircularArray/ , https://docs.lightburnsoftware.com/latest/Reference/CopyAlongPath/ , https://docs.lightburnsoftware.com/latest/Reference/Align/ , https://docs.lightburnsoftware.com/latest/Reference/Distribute/ , https://docs.lightburnsoftware.com/latest/Reference/Nesting/TrueNest/ , https://docs.lightburnsoftware.com/latest/Reference/Nesting/QuickNest/

- **Grid Array:**
  - Columns and rows, or a total width and height that sets the count automatically.
  - Spacing measured center-to-center or edge-to-edge.
  - Shift alternate columns or rows, shift by half, reverse order per axis, and mirror alternate copies.
  - **Random orientation** with a seed, so the pattern repeats.
  - Auto-increment variable text.
  - **Virtual array**: linked clones that follow the original, drawn dashed and not editable.
  - Group or select the results.
- **Circular Array:** copies, center (X/Y or the last-selected object), start and end angle (partial arcs), step, rotate copies or keep them upright, auto-increment variable text.
- **Copy Along Path:** a fixed count or fixed spacing, rotate to follow the path, scale progressively to an end percentage, auto-increment variable text.
- **Align:** seven alignments (centers, vertical and horizontal centers, left, right, top, bottom).
  - The reference object is the last one selected by default. Ctrl-clicking twice makes an object the reference.
  - A locked object always acts as the anchor.
- **Distribute:** by edge spacing or by centers, horizontally or vertically. **Move Together** makes edges touch.
- **Dock** slides objects to a workspace edge or to the nearest object.
- **Move Selected Objects** sends a selection to a workspace corner or center, or under the head.
- **Two-point rotate/scale**, **Mirror Across Line**, **Push in Draw Order**, and **Lock/Unlock**.
- **Nesting:**
  - **Quick Nest** (2.1) packs **bounding boxes**. It runs offline and can rotate in 90° steps.
  - **True Nest** (2.2, **Pro only**) nests by the real outlines.
    - Allowed rotation steps, from 1° up to 90° or none.
    - Padding, and an edge buffer from the container.
    - Lock inner objects, so holes move with their parts.
    - **Multipage**: overflow parts go onto new sheet pages.
    - An "Optimize" time and quality level, and Stop Nesting keeps the current best layout.
    - The container is a selected rectangle.
  - **SVGNest** is an external web service.

### 3.10 Image tools
Sources: https://docs.lightburnsoftware.com/latest/Reference/AdjustImage/ , https://docs.lightburnsoftware.com/latest/Reference/TraceImage/ , https://docs.lightburnsoftware.com/latest/Reference/ApplyMaskToImage/ , https://docs.lightburnsoftware.com/latest/Reference/ConvertToBitmap/ , https://docs.lightburnsoftware.com/latest/Reference/ImageOptions/ , https://docs.lightburnsoftware.com/latest/Reference/Import3DModelCreateDepthMap/

- **Adjust Image:**
  - Side-by-side original and processed previews, with zoom and pan kept in sync.
  - Layer settings on the left (image mode and the rest), which apply to every image on that layer.
  - Image settings on the right (contrast, brightness, gamma, enhance).
  - Invert display.
  - Presets: two built in ("Basic", "Black Paint on White"), plus user presets that can be saved, imported and exported.
- **Trace Image:**
  - Cutoff and Threshold set the brightness band (0 to 255).
  - **Trace Transparency** traces the alpha outline only.
  - **Center Line Trace** (2.2) traces single-line strokes.
  - **Sketch Trace** detects edges by local contrast, for uneven lighting.
  - Ignore Less Than removes specks. Smoothness goes from 0 (all lines) to 1.33 (all curves). Optimize defaults to 0.2.
  - Fade image, show points, crop the trace region by dragging, and optionally delete the image afterward.
  - The result is grouped.
  - **Multi-File Trace** (Labs) does batch tracing.
- **Mask:** a closed vector on a Tool or Line layer (groups and text work) hides part of an image without destroying it. It can be removed or flattened later. **Crop Image** applies a mask and flattens it immediately.
- **Convert to Bitmap:** render outlines, fills, or follow the layer settings; choose the DPI. The vector is deleted.
- **Image Options:** Refresh from disk, Replace, and Replace to Fit.
- **Save Processed Bitmap** exports the dithered result.
- **Import 3D model** (2.2): STL, 3MF, AMF, OBJ, OFF and PLY become a **depth map**.
  - Orientation presets and resizing.
  - 8- or 16-bit depth and resolution.
  - Transparent background, invert, equalize, automatic or manual depth cutoff, and an outline.
  - Re-editable later. Depth maps are drawn in red tones.

### 3.11 Warp and other modifiers
Sources: https://docs.lightburnsoftware.com/latest/Reference/WarpDeform/ , https://docs.lightburnsoftware.com/latest/Reference/ResizeSlots/ , https://docs.lightburnsoftware.com/latest/Reference/GeneratePathFromCut/ , https://docs.lightburnsoftware.com/latest/Reference/Measure/

- **Warp** (4 corner handles) and **Deform** (a 4×4 grid of handles). Shift and Alt keep changes symmetric, and double-clicking a handle resets it.
- **Resize Slots & Tabs:** old thickness → new thickness, with a tolerance. Options adjust slot depth, slot width, or tab height. It does not work on internal mortises.
- **Generate Path From Cut** (replaces "Convert to Cut"): turns the effective toolpath into real geometry, including kerf, tabs and perforation, and works for fills and images. Useful to export to other software.
- **Rubber-band outline** wraps the selection, and **Tangent circle** fits a circle to three circles.
- **Measure:** hovering shows perimeter, W/H, open or closed, and area. On a segment it shows length, endpoints, angle, and arc radius and center. Click-drag measures a temporary line, with Shift constraining the angle.

---

## 4. Device support, connection and machine control

### 4.1 Supported device types
Source: https://docs.lightburnsoftware.com/latest/Reference/DeviceTypes/

| Family | Device type | Connection | Tier |
|---|---|---|---|
| GCode | GRBL | USB or Network | Core/Pro |
| GCode | GRBL-LPC | USB or Network | Core/Pro |
| GCode | GRBL-M3 (≤1.1e) | USB | Core/Pro |
| GCode | Smoothieware | USB | Core/Pro |
| GCode | Marlin, SnapMaker (Marlin) | USB | Core/Pro |
| GCode | Gerbil-STM | USB | Core/Pro |
| GCode | LinuxCNC | USB | Core/Pro |
| GCode | **Custom GCode**, with templates for GRBL, GRBL M3, **grblHAL**, **FluidNC**, GRBL-STM, Smoothie, Marlin, LinuxCNC, UCCNC, Duet/RepRap (serial and HTTP), Creality Falcon HTTP, WeCreat, Masso, Generic | USB or Network | Core/Pro |
| DSP | **Ruida** | USB, Network, LightBurn Bridge | Pro |
| DSP | Trocen-AWC | USB or Network | Pro |
| DSP | TopWisdom | USB | Pro |
| DSP | ZhiYuan | Network | Pro |
| Galvo | EZCad2 (JCZ) | USB | Pro |
| Galvo | EZCad3 (Labs) | USB | Pro |
| Galvo | BSLFiber (SeaCAD) | USB | Pro |
| Galvo | ACCELaser HD1 | USB or Network | Pro |
| Vendor | Epilog (Labs) | Network | Pro |
| Vendor | xTool | USB or Network | Core/Pro |
| Vendor | Emblaser 1/2/Core/Pro, Cubiio 2, CanCam, Fabkit, iLaser | various | Core/Pro |
| Other | No Machine (placeholder) | none | |

- Also new in 2.2: initial **Bambu R1** support (GCode export only). https://docs.lightburnsoftware.com/latest/NewFeatures/
- grblHAL and FluidNC have no device type of their own; they come in through Custom GCode templates.

### 4.2 Adding a device
Sources: https://docs.lightburnsoftware.com/latest/Reference/Devices/ , https://docs.lightburnsoftware.com/latest/GetStarted/FindMyLaser/ , https://docs.lightburnsoftware.com/latest/GetStarted/CreateManually/ , https://docs.lightburnsoftware.com/latest/GetStarted/AddGalvo/ , https://docs.lightburnsoftware.com/latest/Guides/GRBLNetworkConnection/

- **Devices window:** Find My Laser, Create Manually, Import (.lbzip, .lbdev, .lbvendor), Export (.lbzip), Edit, Remove.
  - Right-click: Duplicate, Set Icon, Rename, sort, and **Make Default** (the profile that opens on launch).
- **Find My Laser:**
  - Scans USB, or the network for some xTool, Falcon and Epilog models, and lists the lasers it recognizes.
  - Then asks for a name, units, and work area.
  - Type-specific step: GCode asks for the origin (usually front-left) and auto-home; DSP asks for the origin (usually rear-right); galvos import a configuration file.
  - It can miss lasers without drivers, lasers busy in another app, and Marlin controllers.
- **Create Manually wizard:**
  1. Device type.
  2. Connection: Serial/USB, Ethernet or Wi-Fi/TCP, Packet/USB (Ruida fallback), or LightBurn Bridge (Ruida).
  3. IP or hostname, for network connections.
  4. Name and work area size.
  5. **Origin corner.** If wrong, output is mirrored.
  6. Auto-home on connect (GCode).
  7. Review, then Finish.
- **Galvo setup:**
  - Import the vendor config: EZCad2 `markcfg7`/`markcfg0`, EZCad3 `markcfg0` plus `Motors.ini` and the COR file, or SeaCAD `BslCAD.cfg`/`LmcPar.cfg`.
  - Use **one profile per lens**; duplicating a profile is recommended.
  - USB only.
- **GRBL over Wi-Fi:** set the network mode, SSID and password from the Console (`$50`, `$53`, `$54` on the example device), then create a TCP device by IP. If transfers stutter, use Synchronous mode.

### 4.3 Device Settings: Basic
Source: https://docs.lightburnsoftware.com/latest/Reference/DeviceSettings/BasicSettings/

- **General:**
  - Tab pulse width.
  - **Job checklist** shown before Start or Send (editable).
  - Frame continuously.
  - Overwrite files on the controller.
  - Save rotary settings with the project.
  - **Scanning Offset Adjust**: a speed→offset table that corrects raster ghosting from firing lag. It can be read from and written to Ruida. https://docs.lightburnsoftware.com/latest/Guides/ScanningOffsetAdjustment/
- **GCode devices:**
  - Auto-home on startup.
  - **Swap X/Y.**
  - **Fast whitespace scan.**
  - Enable `$J` jogging, the DTR signal, and the laser Fire button.
  - Laser on when framing.
  - **Out-of-bounds warning.**
  - **GCode clustering**, which compresses commands.
  - Return to finish position.
  - Air assist M7 or M8.
  - **S-value max** (1000 on current GRBL, 255 on old builds).
  - Baud rate (115200 for GRBL, 250000 for Marlin) and network port (23 by default, sometimes 8080).
  - **Transfer mode**: Buffered or Synchronous. Target buffer size, with an override.
  - Poll for the laser position.
- **DSP devices:**
  - Start and end delay (for exhaust fans).
  - Laser 1 and 2 names, and an RF tube flag (suppresses the zero-min-power warning).
  - Enable Laser 2, only one laser at a time, and Laser 2 offset.
  - **Increment filename on Send.**
  - **Disable Start button**, so jobs must be Sent.
  - Check bounds when framing.
  - Network timeout and IP address.

### 4.4 Device Settings: Dimensions / Units
Source: https://docs.lightburnsoftware.com/latest/Reference/DeviceSettings/DimensionsUnits/

- Width and height.
- A **CNC machine** flag for a rear-right origin with negative coordinates. **Machine Coordinates** for G54 users.
- Origin corner, and **Laser Offset** (red-dot pointer to beam).
- Enable U axis.
- **Device units** (metric or imperial).
- **Control units**: mm/s or mm/min, linked or unlinked to the design units.
- **Z control:**
  - Enable Z, Reverse Z, **Relative Z only** (the start height is zero), **Optimize Z moves**.
  - Special flags for OMTech Polar and the Ruida KT332N.
- **Device classification** for xTool and Falcon HTTP devices: model and laser source or wavelength.
- When Z is enabled, the Cuts/Layers window gets a **material height** field so focus can be computed.

### 4.5 Device Settings: GCode, Custom GCode, Additional
Sources: https://docs.lightburnsoftware.com/latest/Reference/DeviceSettings/GCode/ , https://docs.lightburnsoftware.com/latest/Reference/DeviceSettings/CustomGCode/ , https://docs.lightburnsoftware.com/latest/Reference/DeviceSettings/AdditionalSettings/

- **GCode tab:**
  - Start and end scripts (not validated).
  - Use G0 for overscan moves.
  - Emit S with every G1.
  - Fetch firmware settings on connect.
  - Check for workpiece offsets (G54) on connect.
- **Custom GCode device templates:**
  - Tool on/off (and a second tool), Fire on/off, Pierce, Variable power.
  - Cut, Raster and Rapid moves; Safe rapid; Dwell (s or ms).
  - Metric and imperial modal codes; work coordinate system (G54 to G56).
  - Air on/off. User start/end, layer start, and job end scripts.
  - Pause, Resume, Abort; Get Position and Get Status; Home; Focus Z.
  - Custom error and alarm tables.
  - Placeholders for x, y, z, rotary axes, speed, power, dwell and tool.
  - Template syntax: `[ ]` omits a word whose value hasn't changed, `*` drops the whole line, `|REL|`, `|ABS|` and `|RESTORE|` switch modes, and `\xNN` writes control characters.
- **Additional (simulation only):** these make time estimates match the machine.
  - **Read from controller**.
  - Max speed X/Y, cut acceleration X/Y, engrave acceleration X/Y.
  - Corner accuracy and minimum corner speed.
  - Cut speed scale and global speed scale (fudge factors).

### 4.6 Firmware (machine) settings
Source: https://docs.lightburnsoftware.com/latest/Reference/MachineSettings/

- Available for Ruida, TopWisdom and GRBL.
- **Read** and **Write** (nothing is saved until Write).
- **Save** and **Load** `.lbset` files. Load overwrites everything.
- **Automatic backup on every Write**, with a restore option.
- A hidden "Vendor settings" group shows a warning when expanded.
- **Calibrate Axis** fixes steps/mm: enter the requested length and the measured length, then Write.
- Related: **Get Controller Info**. https://docs.lightburnsoftware.com/latest/Reference/GetControllerInfo/

### 4.7 Origins and job placement
Sources: https://docs.lightburnsoftware.com/latest/Reference/CoordinatesOrigin/ , https://docs.lightburnsoftware.com/latest/Reference/CutSelectedGraphics/ , https://docs.lightburnsoftware.com/latest/Reference/PositionLaser/ , https://docs.lightburnsoftware.com/latest/Reference/SetStartPoint/

- **Start From modes:**
  - **Absolute Coords**: the canvas maps 1:1 onto the machine. Needs homing. The Job Origin selector is greyed out.
  - **Current Position**: the job is placed relative to where the head is now.
  - **User Origin**: like Current Position, but relative to a stored point that "Go to Origin" can return to.
- **Job Origin** is a 9-point anchor on the job's bounding box.
- Exceptions:
  - Thunder Titan controllers treat Current Position as User Origin. In 2.2 the Current Position option is removed for them.
  - **Galvos are always absolute.**
  - Finish Position applies to GCode controllers only.
- **Cut Selected Graphics** outputs only the selection. **Use Selection Origin** computes the job origin from the selection or from the whole design.
- **Position Laser** moves the head to a point clicked on the canvas (needs homing; switches off after about 10 s). **Move Laser to Selection** does the same for a selected object.
- **Set Start Point** picks the start node and direction per shape. Shift reverses direction and Ctrl resets. Some optimization options can override it.

### 4.8 Framing
Sources: https://docs.lightburnsoftware.com/latest/Reference/LaserWindow/ , https://docs.lightburnsoftware.com/latest/Reference/GalvoFraming/

- **Gantry:** bounding-box or rubber-band frame, optionally continuous and optionally with the laser on.
- **Galvo Live Framing window:**
  - Styles **Bounds**, **Hull** and **Contour**; F1 cycles between them.
  - Frame shapes individually, image bounds by transparency, outside shapes only, or tool layers only.
  - Nudge, rotate and scale the art from the keyboard while framing.
  - Production counters: **Count** with reset, **Repeat N**, **Run continuously**, and **Stop At N**, which works with foot switches.

### 4.9 Galvo specifics
Sources: https://docs.lightburnsoftware.com/latest/Reference/DeviceSettings/GalvoBasicSettings/ , https://docs.lightburnsoftware.com/latest/Reference/DeviceSettings/GalvoPorts/ , https://docs.lightburnsoftware.com/latest/Reference/CalibrateGalvoLens/ , https://docs.lightburnsoftware.com/latest/Reference/GalvoMoveWindow/ , https://docs.lightburnsoftware.com/latest/Reference/DeviceSettings/ExternalAxesSettings/

- **Field settings:** width and height, X/Y offset, and angle.
- **Red dot:** offset, scale, and rest position.
- **Lens correction:**
  - Load an EZCAD **COR** file, or enter values per galvo.
  - Choose which galvo is X; negate an axis; scale.
  - **Bulge**, **Skew** and **Trapezoid** corrections.
  - Frame speed and maximum speed.
- **Jump settings and delay defaults** (On, Off, End and Polygon TC).
- Other options: sound when the job ends, **require framing before start**, the job checklist, and saving rotary settings with the project.
- **Ports and laser:**
  - Laser type: CO2, Fiber, UV or SPI.
    - MOPA: Q-pulse, oscillator off until marking, and a pre-mark delay.
    - PWM minimum and maximum frequency.
    - CO2: tickle and first pulse. UV: Q-pulse limits. SPI: simmer current.
  - **IO:** foot switch start (optionally requiring a full press and release), stop input, external framing input, "done" output, **door interlock**, second-source select, and laser-ready (EZCad3).
  - **Lights:** ready, busy, red dot, blanking, and focus light.
- **Calibrate Galvo Lens wizard (9-point):**
  1. Set the field and a test box at 85–90% of the field.
  2. Choose marking settings.
  3. Pick the output orientation from a picture.
  4. Measure the marked lines and enter the distances.
  5. Apply the corrections, optionally "maximize working area".
  - Then fine-tune with Calibrate Axis on a 100 mm square.
- **Galvo Move window** (EZCad3 and BSL): motorized Z with Machine and Workpiece readouts, home Z, go to Z, saved heights, jog, and "home is 0".
- **External axes:** Z (both) and X/Y (EZCad3). Motor number, steps and distance, acceleration, minimum and maximum steps/s, Z height, origin X/Y, homing timeout, speed, direction and polarity, plus test buttons.
- Concept pages: https://docs.lightburnsoftware.com/latest/Explainers/AboutGalvos/ (not read in detail).

### 4.10 Rotary and cylindrical work
Sources: https://docs.lightburnsoftware.com/latest/Reference/RotaryMode/ , https://docs.lightburnsoftware.com/latest/Reference/RotaryMode/RotaryModeGCode/ , https://docs.lightburnsoftware.com/latest/Reference/RotaryMode/RotaryModeDSP/ , https://docs.lightburnsoftware.com/latest/Reference/RotaryMode/RotaryModeGalvo/ , https://docs.lightburnsoftware.com/latest/Reference/CylinderCorrection/ , https://docs.lightburnsoftware.com/latest/Reference/TaperWarp/

- Opened with Ctrl/Cmd+Shift+R or the Modes toolbar. A status-bar indicator shows when rotary is on.
- **GCode rotary:**
  - Type **Chuck** or **Roller**. Enable, mirror output.
  - Park position (xTool only).
  - **Rotary axis**: Y (the rotary replaces the Y motor), Z, or A.
  - **mm per rotation**, with a **Test** button that should turn exactly 360°.
  - Roller diameter (roller type), object diameter and circumference (linked).
- **DSP rotary:**
  - Same types, using **Steps per rotation**. The axis is usually Y; the U port depends on the controller.
  - **Read settings** from the controller. OK **writes** them, and the controller must be power-cycled.
- **Galvo rotary:**
  - **Split size** (slice width) and **overlap**.
  - Axis X or Y; steps per rotation; minimum and maximum speed, acceleration and return speed.
  - Reverse direction, return to start.
  - Run whole shapes when possible (with a maximum size), output center shift, shape order or slice order.
  - Frame slice by slice, and a **Sanity check** that flags conflicting settings.
- **Cylinder Correction** (galvo, no rotary): warps the output to suit a curved surface.
  - Mirror distance, object diameter, X or Y axis, convex or concave.
  - "Show valid boundary" marks the reachable area.
- **Taper Warp:** which end is the top, top and bottom diameters, and length, for tumblers. It corrects only the diameter difference.
- **Tumbler guide:** https://docs.lightburnsoftware.com/latest/Guides/FullWrapTumblers/ (not read in detail).

### 4.11 Production and auxiliary modes
Sources: https://docs.lightburnsoftware.com/latest/Reference/RepeatMarking/ , https://docs.lightburnsoftware.com/latest/Reference/SplitMarking/ , https://docs.lightburnsoftware.com/latest/Reference/FeederSetup/ , https://docs.lightburnsoftware.com/latest/Reference/CenterFinder/ , https://docs.lightburnsoftware.com/latest/Reference/PrintAndCut/

- **Repeat Marking** (galvo): mark the same job N times on a rotating or linear indexing table.
  - Count and increment in degrees or mm, with "Calculate" for table positions.
  - Pause after each move, completed counter.
  - Position controls: go to zero, jog, set zero.
  - External axis setup: motor, type, orientation, steps, speeds, return, homing, and test.
- **Split Marking** (galvo): designs larger than the field are marked slice by slice while the table moves. It uses the same parameters as galvo rotary.
- **Feeder Setup** (Ruida and Trocen): conveyor auto-feed.
  - Feed distance is the job height, the bed Y, or manual, plus an offset.
  - Repeat count, and a pause or delay after each feed.
- **Center Finder:** jog to three points on round stock. It computes the center, moves the head there, and can add a guide circle.
- **Print and Cut** (gantry, absolute mode, homed):
  - Two crosshair targets on a Tool layer.
  - Jog onto each target and fire low power or use the red dot, then set the target.
  - Choose Scaled or Unscaled.
  - Uses: cutting printed art, tiling designs larger than the bed, re-running a pass, recovering an aborted job.
- **Camera Print and Cut:** see 7.4.

### 4.12 Connectivity and automation
Sources: https://docs.lightburnsoftware.com/latest/Reference/LightBurnBridge/ , https://docs.lightburnsoftware.com/latest/Guides/AutomationWithUDP/ , https://docs.lightburnsoftware.com/latest/Reference/RestAPI/

- **LightBurn Bridge:** LightBurn's own Wi-Fi-to-Ethernet appliance for Ruida controllers, with a discovery wizard. Transfers are faster than USB.
- **UDP automation:** commands on port 19840, replies on 19841.
  - Commands: LOADFILE, FORCELOAD, IMPORT, LASER (select a device), START, STATUS, PING, CLOSE, FORCECLOSE.
  - Replies are `OK`, `!` (failure) or `?` (unknown command).
  - A Windows helper can launch LightBurn and load a file.
- **REST API** (2.2, Labs):
  - Port 19520, local only by default. Network access is opt-in.
  - Each new extension needs a per-client approval pop-up (30 s timeout). Approvals can be revoked.
  - A per-device port can be set when several instances run.
  - Sample Inkscape and FreeCAD extensions. Public endpoint documentation is "coming soon" (GitHub LightBurn-REST).
- Other: CorelDRAW macro (https://docs.lightburnsoftware.com/latest/Guides/CorelDRAWMacroSetup/), shared settings for multiple users, and multiple instances (not read in detail).

---

## 5. Optimization, cut planning and estimation

### 5.1 Optimization Settings
Source: https://docs.lightburnsoftware.com/latest/Reference/OptimizationSettings/

- A **master switch** "Enable optimization". When off, shapes cut in drawing order.
- **Order by** a priority list of Layer, Group and Priority. Users reorder or remove entries.
- **Cut inner shapes first**: holes before the outline around them. The outline must be closed.
- **Cut in direction order**: top-to-bottom, left-to-right, and so on.
- **Reduce travel moves**: nearest-neighbor ordering.
- **Hide backlash**: orders cuts so start and end misalignment is less visible. It overrides some other options.
- **Reduce direction changes.**
- **Choose best starting point**: any node can be the start.
- **Choose corners if possible**: start at sharp corners to hide the start mark.
- **Choose best direction** per path.
- **Remove overlapping lines** within a distance, so shared edges aren't cut twice.
- **Set as defaults** and **Reset** (Shift resets to factory). The settings are saved in the project file.
- Per-shape **Cut Order Priority** lives in Shape Properties (1.10).

### 5.2 Output-related controls elsewhere
- **Fill Grouping** (all at once, groups, or individually), **Flood Fill**, and **Sort Cuts Last** (1.5).
- **Fast whitespace scan** and **GCode clustering** (4.3). **Overscan** (Fill and Image).
- Overscanning explainer: https://docs.lightburnsoftware.com/latest/Explainers/Overscanning/
  - On GCode, overscan distance is a percentage of speed; at very high values it can make jobs slower.
  - DSP overscans automatically and it can't be changed.
  - Galvos use delays instead.

### 5.3 Time estimation and preview
- Preview gives cut, rapid and total times (1.11). The simulation uses Additional Settings (4.5).
- DSP controllers can compute time on the controller: Calc Time in the File List (1.9).
- Status shows "Busy" with remaining time during a job (1.6).
- **[forum]** Estimates are often off: multi-pass jobs, mm/s vs mm/min confusion, speeds far above the machine maximum with no warning, and missing machine data. https://forum.lightburnsoftware.com/t/for-you-how-accurate-is-the-project-time-estimate-in-preview/187380

---

## 6. Material library and calibration tests

### 6.1 Material Library
Source: https://docs.lightburnsoftware.com/latest/Reference/MaterialLibrary/

- A tree of presets: **Material → Thickness** (or "No thickness" plus a title, for surface operations) **→ Description** (the entry).
- **Create from layer**, including sub-layers.
- **Assign** copies the settings once. **Link** keeps the layer synced to the preset: edits to the preset flow to the layer, and the layer becomes read-only in the editor.
- Edit, **Update from layer**, edit description, duplicate (nest variants such as cut, scan and image under one material), and delete.
- **Library files** (`.clb`): load, save, save as, create, **merge**, rename, unload, select.
- A library is **tied to a device** and auto-loads with it; one library per laser is recommended.
- When switching libraries, linked layers relink by matching name, thickness and description.
- A shared library on a network drive is supported. Others see changes only after a reload or restart.
- Material Library presets can also be pulled into the Material Test and Camera Alignment wizards.

### 6.2 Material Test generator
Source: https://docs.lightburnsoftware.com/latest/Reference/MaterialTest/

- A grid of rectangles, 10×10 by default, varying **two parameters**: speed, power, interval, passes, or (if supported) frequency or Q-pulse.
- Per axis: Count, Min and Max. Cell width and height. Grid center X/Y (absolute mode; otherwise it follows Start From).
- Separate editable settings for the **base cut**, the **labels** (on or off), and a **border** (on or off). Constant settings are printed at the top.
- **Run order goes from safest to riskiest**: fast, low power, wide interval, and few passes first.
- Preview, Frame, Start, Pause, Stop, and save as a machine file or Send.
- **Presets** (`.lbmt`): save, delete, import, export. Four built in (diode and CO2). They are included in user bundles.

### 6.3 Interval Test and Focus Test
Sources: https://docs.lightburnsoftware.com/latest/Reference/IntervalTest/ , https://docs.lightburnsoftware.com/latest/Reference/FocusTest/

- **Interval Test:**
  - Speed, power, number of squares, minimum and maximum interval (about 0.08 to 0.16 mm suggested), square size.
  - Each square is a plain fill or a dithered gradient, with labels.
  - Pick the square whose lines just touch, then save that interval to the library.
- **Focus Test** (motorized Z):
  - Start Z and End Z (relative or from the material height), steps (lines = steps + 1).
  - Speed, max and min power, and "high power mode" (perforated labels).
  - The thinnest line marks best focus. Re-run with a narrower range to refine.
- Also: first-material-test tutorial https://docs.lightburnsoftware.com/latest/GetStarted/FirstMaterialTest/ and the kerf guide https://docs.lightburnsoftware.com/latest/Guides/Test-KerfOffset/ (not read in detail).

---

## 7. Camera

### 7.1 Cameras / Overlays window
Source: https://docs.lightburnsoftware.com/latest/Reference/Cameras/CamerasWindow/

- **Camera kinds:** Overhead, Head-mounted, and LiDAR. Each kind has an overlay toggle, each camera has an eye icon, and the window shows the resolution in px/mm.
- **Update Overlay:**
  - Overhead: captures from all overhead cameras.
  - Head-mounted: **Single** (focuses Z and captures once), **Selected** (stitched captures around the selected shapes), or **Workspace** (stitches the whole bed).
- **Trace Overlay** opens Trace Image on the camera picture. Also Clear, and an opacity slider (minimum 10%).
- **Per-camera status chips:** streaming, included in the overlay, connection, calibration, and alignment. Clicking a chip opens the matching wizard.
- Right-click a camera to Edit, Remove, or Export it (`.lbcm`).
- **Image controls:** exposure, focus, and white balance, each with an auto option.
- **Adjust overlay:** width, height, and X/Y shift.
- **Advanced:** preview frame rate, and capture a still image (calibrated or raw) into the workspace.
- Home, Add Camera, Manage Cameras, Import Camera.
- **Save Background Capture** exports the overlay (File menu).

### 7.2 Camera setup
Sources: https://docs.lightburnsoftware.com/latest/Reference/Cameras/EditCamera/ , https://docs.lightburnsoftware.com/latest/Reference/Cameras/Calibration/ , https://docs.lightburnsoftware.com/latest/Reference/Cameras/Alignment/ , https://docs.lightburnsoftware.com/latest/Reference/Cameras/HeadMountedCamera/

- **Edit Camera:**
  - Name, type and mount (overhead or head).
  - Source: a USB device, or an IP/URL. RTSP is not supported; the camera must provide MJPEG or single frames.
  - Resolution and frame rate.
  - Calibration on or off, remove, import, or run the wizard. The same for alignment.
- **Lens calibration** (once per camera):
  - Uses an **AprilTag** board, printed or shown on a tablet.
  - **Auto Capture** takes a frame when the tags are detected and sharp. Frames can be discarded or skipped.
  - Choose among four distortion models (Extended is the usual choice; Fisheye only for true fisheye lenses).
  - A % score is shown, but the docs say a higher score is not always better.
- **Workspace alignment** (redo whenever the camera moves):
  - **Automatic** (AprilTags; at least 4 of 8 must be detected) or **manual** (4 crosshairs). Both use the same burned pattern.
  - Pattern presets with width, height and feature size, including a two-zone preset for two cameras. Optional filled features. Speed and power from the wizard or the library.
  - Burn the pattern, detect or click the targets, check the overlay, then save.
- **Head-mounted cameras:** stitched overlays. In alignment, mark a usable region to exclude blurry edges. A rigid mount is required; endoscope cameras are recommended.

### 7.3 LiDAR
Source: https://docs.lightburnsoftware.com/latest/Reference/Cameras/LiDAR/

- **ACCELaser HD1 only.** Scans a height map of the selection or the whole bed.
- Scan interval and smoothing. Overlay toggle, size, shift and opacity. Clear.
- Enabling "Include LiDAR data" per layer makes focus follow the surface. This is used for curved or multi-height parts.

### 7.4 Camera Print and Cut (2.2, Labs)
Source: https://docs.lightburnsoftware.com/latest/Reference/CameraPrintAndCut/

- Gantry with a calibrated head camera only.
- Needs **3 or more** non-collinear marks on their own layer (4 corners is best): filled circles about 5 mm, squares, or donuts. There is an option for light marks on dark stock.
- **Find Marks** moves the head from mark to mark and fits automatically.
- **Fit modes:** Auto, Keep size, Resize evenly, Resize and stretch (needs 4 or more marks).
- Search Here, Skip a mark, outlier detection, diagnostics, and Move Laser to Mark.
- Tolerates about ±10% size and about 15% one-axis stretch.

### 7.5 Other camera-related
- Camera selection guide, installation and focusing, and WeCreat camera calibration guide: https://docs.lightburnsoftware.com/latest/Reference/Cameras/CameraSelection/ , https://docs.lightburnsoftware.com/latest/Guides/WeCreatCameraAlignment/ (not read in detail).

---

## 8. File formats and project management

Sources: https://docs.lightburnsoftware.com/latest/Reference/FileManagement/ , https://docs.lightburnsoftware.com/latest/Reference/UI/FileMenu/ , https://docs.lightburnsoftware.com/latest/Explainers/TemplateFiles/ , https://docs.lightburnsoftware.com/latest/Reference/SettingsPreferences/

- **Project files:** `.lbrn2` (current, default) and `.lbrn` (legacy).
  - **Templates** `.lbt` (2.1+) open as a new unsaved copy with every layer setting.
  - Project notes. Multi-page projects (2.2).
- **Import, vector:** AI, SVG, DXF, PDF, PLT/HPGL, and GCode/NC (geometry only).
- **Import, other:** LightBurn and MillMage projects (geometry only, or open the project fully), RDWorks `.rd`/`.rld`, SignCut `.sc`/`.scpro2`.
- **Import, raster:** PNG, JPG, BMP, GIF, TIFF, TGA, WebP.
- **Import, PCB (2.2):** Gerber layers (copper, mask, silk, paste, outline) and Excellon drill files, plus `.gbrjob`.
- **Import, 3D (2.2):** STL, 3MF, AMF, OBJ, OFF, PLY, converted to a depth map (3.10).
- **Import options:** group imported shapes, include hidden AI layers, select and center imports, allow importing onto Tool layers.
  - DXF: unit detection with a fallback unit, auto-close tolerance, ignore text.
  - SVG: 96 or 72 DPI.
  - HPGL precision.
  - Fonts are not embedded in imports; text must be outlined or the font installed. Drag-and-drop import works.
  - **AI- or LLM-generated files may be malformed** (a doc warning).
- **Export:**
  - AI, SVG and DXF; selection only, or everything if nothing is selected. DXF arcs can be true arcs or segments. SVG keeps disabled layers hidden.
  - PNG, JPG or BMP for a single selected image.
  - Processed bitmap, background capture, and print (black only, or colors).
- **Machine files:** GCode (`.gc`/`.nc`), Ruida `.rd`, TopWisdom `.out`, Trocen `.ud5`. These run without LightBurn connected. Run Machine File loads them back.
- **Output tolerance:** "Curve tolerance" (0.05 mm by default) is the maximum chord error for curves sent to the laser.
- **Settings and backup:**
  - Auto-save interval.
  - Preferences export and import (`.lbprefs`), with 50 automatic backups.
  - **User bundles** (`.lbzip`) hold settings, devices, libraries, hotkeys and presets, for migration.
  - Device export (`.lbzip`). Camera export (`.lbcm`). Material library (`.clb`). Material test presets (`.lbmt`). Firmware backups (`.lbset`).
  - **Job log CSV** records each run's project, profile and time.
- The docs warn that **cloud-synced folders can corrupt files**.

### 8.1 Preferences (complete list, by tab)
Source: https://docs.lightburnsoftware.com/latest/Reference/SettingsPreferences/

- **Editor:**
  - Update checks, auto-save, opening files in an already-running copy, **Beginner Mode**.
  - Startup states for Cut Selected and Selection Origin, and whether to save them in the project.
  - Ignore out-of-bounds shapes.
  - **Ignore Start when the monitor is asleep.** Keep the Start button from holding keyboard focus.
  - Invert zoom, load default layer settings, choice of file dialog.
  - Error sound when a Send fails. **Job log.** Save the job origin in the project. Remember transform toggles.
  - Return to Select after drawing. Text defaults. System clipboard.
- **Units and Grids:** click tolerance, grid contrast, grid and object snap distances, nudge increments, snap toggles, design units, visual grid spacing.
- **Display:**
  - Theme (light, dark or system), cursor and node size, curve quality, antialiasing, high-DPI options.
  - Filled rendering, font size, startup display checks, reduce motion.
  - Rotary and cylinder toggles in the Laser window.
  - Full-screen crosshair cursor, palette labels, work-area center cross, icon size, dark background.
- **Import/Export:** see the list above.
- **Camera:** capture backend (Windows), default overlay color or black-and-white, preview quality and frame-rate cap, default camera mode.
- **Extensions:** REST API authorizations and network access, and the API docs link.
- Also: **Hotkey editor** (https://docs.lightburnsoftware.com/latest/Reference/EditHotkeys/), language menu, and topic-aware tooltips with F1 help.

### 8.2 Beginner Mode
Source: https://docs.lightburnsoftware.com/latest/Reference/BeginnerMode/

- Hides the transform toggles, machine-file save and run, Optimization Settings, Cut Selected, and the rotary and cylinder toggles.
- Uses a simplified Arrange toolbar where Align opens a preview helper, and the Boolean Assistant replaces the separate boolean tools.
- Hides advanced cut settings: fill is forced to bi-directional, all shapes at once, 0°.
- Hides tabs and Set Start Point.

---

## 9. Licensing and trial (brief)

Sources: https://docs.lightburnsoftware.com/latest/Licensing/LicenseFAQ/

- **Core** covers GCode devices. **Pro** adds DSP, galvo, and True Nest. "Try Pro" in License Management lets users test Pro device types. The trial length is not stated on the FAQ page.
- **3 seats** (activations) per key; more can be bought. Floating, system-locked, educational and volume licenses exist.
- The license is **perpetual**, with **1 year of updates**. After that, versions released within the window keep working.
- **Renewal:** $40 for another year (extending early adds 2 bonus months), or automatic yearly renewal at $34. Upgrading to Pro does not extend the update window.
- Some device types are marked **Labs** (EZCad3, Epilog, the REST API, Camera Print and Cut, Multi-File Trace): experimental and subject to change.

---

## 10. Key workflows and gaps

### 10.1 The 20 most important workflows (beginner → pro)

Each workflow names the functions above that it uses.

1. **Connect a new laser.** Find My Laser or Create Manually → set the origin, size and auto-home → check Ready status (4.2, 1.6).
2. **Import or draw art and assign operations.** Import SVG, DXF or an image, or draw shapes and text → click palette colors → set each layer's mode, speed and power (1.5, 2.1).
3. **Place the job on the material.** Choose the Start From mode and Job Origin; jog or use Position Laser; set a user origin (4.7, 1.7).
4. **Frame, then start.** Bounding-box or rubber-band frame → Start, Pause or Stop. Galvos use live framing (4.8).
5. **Find the right power and speed.** Material Test grid → save the winner to the Material Library (6.2, 6.1).
6. **Dial in focus and line interval.** Focus Test (with Z) and Interval Test (6.3).
7. **Engrave a photo.** Adjust Image (contrast, gamma, enhance) → choose a dither mode and DPI → negative for slate or glass → Preview (3.10, 2.5).
8. **Cut out parts cleanly.** Line layer with passes and Z step, kerf offset, tabs, "cut inner first", and sort cuts last (2.3, 3.8, 5.1).
9. **Make text and badges.** Text with fonts, curved text or text on a path, weld for script fonts, and single-line SHX fonts for fast marking (3.3).
10. **Make serialized or personalized batches.** Variable text (serial, date, CSV) plus a Grid Array with auto-increment, Auto-Advance, and bake if needed (3.4, 3.9).
11. **Trace a logo or sketch to vectors.** Trace Image (threshold, center-line or sketch) → Optimize Shapes → node edit (3.10, 3.6).
12. **Clean up imported vectors.** Select open shapes → close with tolerance, auto-join, delete duplicates, optimize (3.6).
13. **Build designs with booleans and offsets.** Weld, subtract, offset outlines, fillets, cut shapes (3.7).
14. **Fill a sheet.** Grid or circular arrays, Quick or True Nest into a rectangle, multipage overflow (3.9, 1.12).
15. **Engrave tumblers and cylinders.** Rotary setup (chuck or roller, mm per rotation or steps), test turn, taper warp; on galvos, split rotary or cylinder correction (4.10).
16. **Use the camera for placement.** Calibrate the lens → align → update the overlay → drag art onto the material image; trace from the camera (7.1, 7.2).
17. **Cut printed sheets.** Print and Cut with 2 targets, or Camera Print and Cut with 3 or more marks (4.11, 7.4).
18. **Run fiber/MOPA galvo marking.** Import the EZCAD config and lens COR → 9-point lens calibration → per-layer frequency, Q-pulse, wobble, cross-hatch or angle increment, sub-layers for contour plus hatch → production counters and foot switch (4.9, 2.6, 4.8).
19. **Produce in volume.** Send jobs to a DSP controller and run from its panel; feeder; repeat or split marking; job checklist; job log; templates and linked material presets (1.9, 4.11, 4.3, 8).
20. **Tune the machine.** Read and write firmware settings with backups; calibrate axis steps; scanning offset table for raster ghosting; Additional Settings for accurate time estimates; custom GCode templates and macros; UDP or REST automation (4.6, 4.3, 4.5, 1.8, 4.12).

### 10.2 Reported gaps and pain points, and how an original competitor could do better

**User-reported [forum]:**
- **Time estimates are unreliable.** Multi-pass jobs, unit mix-ups (mm/s vs mm/min) and speeds above the machine maximum get no warning. https://forum.lightburnsoftware.com/t/for-you-how-accurate-is-the-project-time-estimate-in-preview/187380
  → Use a machine-profile-aware motion simulator, warn when a speed exceeds the profile's maximum, show units explicitly, and learn from actual run times.
- **Camera overlay and alignment are fragile.** The overlay may not cover the whole bed, errors of up to about 20 mm were reported after a version update, and repeated recalibration is common. https://forum.lightburnsoftware.com/t/camera-overlay-help-suggetions/187945
  → Guided calibration with a live error map, overscan or extension of the overlay, and a self-check after updates.
- **Layer count is capped at about 30.** The palette defines layers, and the cap is inherited from Ruida/RDWorks. https://forum.lightburnsoftware.com/t/i-would-like-to-be-able-to-have-more-than-32-cuts-defined/175476
  → Make operations independent of color, with unlimited named operations.
- **Performance with complex art and many images.** Users report stutter even when CPU use is low; staff suggest switching to wireframe or coarse rendering. https://forum.lightburnsoftware.com/t/lightburn-gets-stuttery-with-complex-designs/166753
  → GPU canvas and level-of-detail rendering.
- **Feature-request process.** Users see little visible response to requests on the Fider board. Top requests were a **mobile/tablet app**, nesting (now True Nest, **Pro only**), and **folders and search in the Art Library**. https://forum.lightburnsoftware.com/t/is-fider-feature-request-site-helpful/103880
- **Jog panel usability.** Buttons are small on high-DPI screens; the Home button sits next to the jog arrows (risky on machines without limit switches); jog step presets are inflexible; modifier multipliers are hard to discover; framing turns the laser off too early. https://forum.lightburnsoftware.com/t/feature-suggestions/22399
- **Job/cost logging.** Users want per-layer and total time logs for billing. Today's job log CSV holds only project, profile and time. https://forum.lightburnsoftware.com/t/feature-request-job-logs/156032
- **Tabs.** Users asked to combine even spacing with a minimum tab count; marked done in a later release. https://forum.lightburnsoftware.com/t/feature-request-more-tabs-options/37765

**From reading the docs [analysis]:**
- **Behavior differs heavily by controller.**
  - PWM override and Dot mode are Ruida-only; PPI is Trocen-only.
  - DSP overscan can't be configured; galvos have no Start From or Job Origin.
  - The Console and Macros work only on GCode devices.
  - Galvos connect over USB only.
  - LiDAR works only on ACCELaser; Feeder only on Ruida and Trocen.
  - → An abstraction layer with consistent features across controllers would be a differentiator.
- **Paywalls:** DSP, galvo and True Nest require Pro, and updates require yearly renewal.
- **Offset Fill can hang LightBurn** on complex art, and Flood Fill is sensitive to machine tuning.
- **Material Library:** linked layers are read-only, sync across computers needs a manual reload, and the docs warn that cloud folders can corrupt files.
- **Absolute-coordinate dependency:** Print and Cut needs a homed machine and Absolute Coords. Moving the head by hand breaks alignment.
- **Sub-layer cap of 11.** The old Fill+Line mode was removed in favor of sub-layers.
- **Labs features** (EZCad3, Epilog, REST API, Camera Print and Cut) are still in flux, and the REST endpoints are not publicly documented yet.
- **No built-in cloud or mobile control**, and no queue for running multiple machines. Automation is limited to UDP and the local REST API.
  - → Opportunity: a farm or queue view, phone monitoring, and job costing. These would fit naturally with an existing 3D-printing farm product.
- **Import fragility:** fonts aren't embedded, AI-generated files can be malformed, and DXF needs unit guessing.
  - → Robust import with repair suggestions.
- **Many safety-critical toggles live in different places**: laser on while framing, Fire button, Start-button focus, ignore Start when the monitor is asleep. A unified safety panel and interlock awareness would be a clear improvement.

---

### Appendix: pages read (count ≈ 125 docs + 8 forum threads)
The main pages are cited inline above. Only one page could not be fetched: https://docs.lightburnsoftware.com/latest/Reference/ColorPalette/ (palette facts come from the Window Menu and UI Tour pages instead).
