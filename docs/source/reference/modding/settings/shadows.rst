.. Modified by ItsThatNova, 2026-12-24. See FORK-NOTES.md.

Shadows Settings
################

.. omw-setting::
   :title: enable shadows
   :type: boolean
   :range: true, false
   :default: false
   :location: :bdg-info:`In Game > Settings > Options > Video > Shadows`

   Enable or disable shadow rendering using shadow mapping.
   More realistic but may reduce performance.

.. omw-setting::
   :title: number of shadow maps
   :type: int
   :range: 1 to 8
   :default: 3

   Number of shadow maps used.
   More maps improve shadow quality but may reduce performance or cause texture conflicts.

.. omw-setting::
   :title: maximum shadow map distance
   :type: float32
   :range: full 32-bit float range
   :default: 8192
   :location: :bdg-info:`In Game > Settings > Options > Video > Shadows`

   Maximum distance shadows cover from the camera.
   Set ≤ 0 to disable distance limit.

.. omw-setting::
   :title: shadow fade start
   :type: float32
   :range: [0, 1]
   :default: 0.9

   Fraction of maximum shadow distance at which shadows start fading.
   No effect if distance limit disabled.

.. omw-setting::
   :title: enable debug hud
   :type: boolean
   :range: true, false
   :default: false

   Show debug HUD visualizing shadow map contents.
   Recommended for developers or advanced users.

.. omw-setting::
   :title: enable debug overlay
   :type: boolean
   :range: true, false
   :default: false

   Show debug overlay showing shadow map coverage areas.
   Recommended for advanced debugging.

.. omw-setting::
   :title: compute scene bounds
   :type: string
   :range: primitives | bounds | none
   :default: bounds
   :location: :bdg-info:`In Game > Settings > Options > Video > Shadows`

   Method to compute shadow map coverage:
   - `primitives`: better shadows, higher CPU cost
   - `bounds`: better performance, lower quality
   - `none`: disables computation

.. omw-setting::
   :title: shadow map resolution
   :type: int
   :range: dependent on GPU/driver
   :default: 1024
   :location: :bdg-info:`In Game > Settings > Options > Video > Shadows`

   Size of shadow maps.
   Higher values improve quality but increase GPU load.
   Powers of two may perform better on some hardware.

.. omw-setting::
   :title: actor shadows
   :type: boolean
   :range: true, false
   :default: false
   :location: :bdg-info:`In Game > Settings > Options > Video > Shadows`

   Enable shadows cast by NPCs and creatures.
   May reduce performance.

.. omw-setting::
   :title: shadow softness
   :type: int
   :range: 0 to 2
   :default: 0
   :location: :bdg-info:`In Game > Settings > Options > Video > Shadows`

   Blend the edges of shadows, which hides their blocky look at a low shadow map resolution. 0 turns it off.
   Reads the shadow map at least 4 or 9 times per pixel instead of once, which adds work for the GPU,
   above all at a high screen resolution. It does not change the work of the CPU.
   The blur is 2 or 3 shadow map texels wide in each direction, so it looks wider at a lower resolution
   and further away. 2 can be too blurry at a resolution of 512. Fine shadows fade, and shadows can start further from what casts them,
   because the polygon offset factor is multiplied by 2 or 3.
   Leave it at 0 with shaders that replace OpenMW's shadow filter. They are not softened,
   but still get the larger polygon offset.

.. omw-setting::
   :title: stable shadow maps
   :type: boolean
   :range: true, false
   :default: false
   :location: :bdg-info:`In Game > Settings > Options > Video > Shadows`

   Keep the shadow maps in place while the camera moves and turns, so shadow edges shimmer less.
   Normally each map is fitted to the view every frame, which gives more detail but moves its pixels over the ground.
   Stable maps are larger and spread their detail evenly, so shadows are coarser at the same resolution,
   most of all near the camera. Shadow edges can still creep slowly as the sun moves.
   Leave it off with replacement shaders that blend between shadow maps: parts of the shadows go missing
   at different distances.
   It has no effect in stereo with shared shadow maps.

.. omw-setting::
   :title: distant actor shadows
   :type: boolean
   :range: true, false
   :default: false
   :location: :bdg-info:`In Game > Settings > Options > Video > Shadows`

   Draw NPCs and creatures into the farthest shadow map outdoors.
   Off removes their shadows in the distance, which may improve performance in crowded places.
   Turn it on to keep them, as in regular OpenMW.
   Where the shadows stop is not a fixed distance. It depends on the view, the split settings,
   the maximum shadow map distance and the number of shadow maps.
   A high split ratio or a low maximum distance brings it close to the camera.
   It has no effect without actor shadows or with a single shadow map.

.. omw-setting::
   :title: distant shadow minimum size
   :type: float32
   :range: ≥ 0
   :default: 128.0
   :location: :bdg-info:`In Game > Settings > Options > Video > Shadows`

   Leave objects with a smaller radius, in game units, out of the farthest shadow map outdoors.
   A person has a radius of about 70, and a door of about 120.
   Removes the distant shadows of small things such as clutter, plants, lamps, crates and most doors,
   and may improve performance in crowded places.
   Scenery that object paging has merged keeps its shadows, and so does the terrain.
   Actors have their own option. Where the shadows stop varies as described for distant actor shadows.
   It has no effect without object shadows or with a single shadow map. 0 keeps all shadows.

.. omw-setting::
   :title: player shadows
   :type: boolean
   :range: true, false
   :default: false
   :location: :bdg-info:`In Game > Settings > Options > Video > Shadows`

   Enable shadows cast by the player character.
   May reduce performance.

.. omw-setting::
   :title: terrain shadows
   :type: boolean
   :range: true, false
   :default: false
   :location: :bdg-info:`In Game > Settings > Options > Video > Shadows`

   Enable shadows cast by terrain.
   May reduce performance.

.. omw-setting::
   :title: object shadows
   :type: boolean
   :range: true, false
   :default: false
   :location: :bdg-info:`In Game > Settings > Options > Video > Shadows`

   Enable shadows cast by static objects.
   May reduce performance.

.. omw-setting::
   :title: enable indoor shadows
   :type: boolean
   :range: true, false
   :default: false
   :location: :bdg-info:`In Game > Settings > Options > Video > Shadows`

   Enable shadows indoors.
   Only actors cast shadows indoors without full ceiling shadows.
   Can cause shadows appearing through objects.

.. omw-setting::
   :title: polygon offset factor
   :type: float32
   :range: full 32-bit float range, sensibly >1.0
   :default: 1.1

   Polygon offset factor for shadow map rendering.
   Reduces shadow flicker but may increase Peter Panning.

.. omw-setting::
   :title: polygon offset units
   :type: float32
   :range: full 32-bit float range, sensibly 1 to 10
   :default: 4.0

   Polygon offset units for shadow map rendering.
   Works with offset factor to reduce artifacts.

.. omw-setting::
   :title: normal offset distance
   :type: float32
   :range: full 32-bit float range, sensibly 0 to 2
   :default: 1.0

   Distance along surface normal to project shadow coordinates.
   Reduces flicker with less Peter Panning than polygon offset.

.. omw-setting::
   :title: use front face culling
   :type: boolean
   :range: true, false
   :default: false

   Exclude front faces from shadow maps for performance.
   May increase Peter Panning artifacts.

.. omw-setting::
   :title: split point uniform logarithmic ratio
   :type: float32
   :range: [0, 1]
   :default: 0.5
   :location: :bdg-info:`In Game > Settings > Options > Video > Shadows`

   Controls balance between logarithmic and uniform split points for shadow splits.
   Adjust when using large view distances or distant terrain.
   Higher values make nearby shadows sharper and distant shadows coarser.

.. omw-setting::
   :title: split point bias
   :type: float32
   :range: full C++ float range
   :default: 0.0

   Bias parameter used in shadow split computation.
   Non-zero values can cause unusual behavior.

.. omw-setting::
   :title: minimum lispsm near far ratio
   :type: float32
   :range: > 0
   :default: 0.25

   Minimum near/far ratio for Light Space Perspective Shadow Map.
   Controls distribution of shadow detail near and far from the camera.
