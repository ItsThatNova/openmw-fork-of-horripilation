.. Modified by ItsThatNova, 2026-12-23. See FORK-NOTES.md.

Models Settings
###############

.. omw-setting::
   :title: xbaseanim
   :type: string
   :default: meshes/xbase_anim.nif

   Path to the 3rd person base animation model file; expects a matching KF file.
   For COLLADA, use the same file for all animation entries with corresponding textkeys.

.. omw-setting::
   :title: baseanim
   :type: string
   :default: meshes/base_anim.nif

   Path to the 3rd person base model file with textkeys data.

.. omw-setting::
   :title: xbaseanim1st
   :type: string
   :default: meshes/xbase_anim.1st.nif

   Path to the 1st person base animation model file; expects a matching KF file.

.. omw-setting::
   :title: baseanimkna
   :type: string
   :default: meshes/base_animkna.nif

   Path to the 3rd person beast race base model with textkeys data.

.. omw-setting::
   :title: baseanimkna1st
   :type: string
   :default: meshes/base_animkna.1st.nif

   Path to the 1st person beast race base animation model.

.. omw-setting::
   :title: xbaseanimfemale
   :type: string
   :default: meshes/xbase_anim_female.nif

   Path to the 3rd person female base animation model.

.. omw-setting::
   :title: baseanimfemale
   :type: string
   :default: meshes/base_anim_female.nif

   Path to the 3rd person female base model with textkeys data.

.. omw-setting::
   :title: baseanimfemale1st
   :type: string
   :default: meshes/base_anim_female.1st.nif

   Path to the 1st person female base model with textkeys data.

.. omw-setting::
   :title: wolfskin
   :type: string
   :default: meshes/wolf/skin.nif

   Path to the 3rd person werewolf skin model.

.. omw-setting::
   :title: wolfskin1st
   :type: string
   :default: meshes/wolf/skin.1st.nif

   Path to the 1st person werewolf skin model.

.. omw-setting::
   :title: xargonianswimkna
   :type: string
   :default: meshes/xargonian_swimkna.nif

   Path to the Argonian swimkna model.

.. omw-setting::
   :title: xbaseanimkf
   :type: string
   :default: meshes/xbase_anim.kf

   Animation file for xbaseanim 3rd person animations.

.. omw-setting::
   :title: xbaseanim1stkf
   :type: string
   :default: meshes/xbase_anim.1st.kf

   Animation file for xbaseanim 1st person animations.

.. omw-setting::
   :title: xbaseanimfemalekf
   :type: string
   :default: meshes/xbase_anim_female.kf

   Animation file for xbaseanim female animations.

.. omw-setting::
   :title: xargonianswimknakf
   :type: string
   :default: meshes/xargonian_swimkna.kf

   Animation file for xargonianswimkna animations.

.. omw-setting::
   :title: skyatmosphere
   :type: string
   :default: meshes/sky_atmosphere.nif

   Sky atmosphere mesh for the top half of the sky.

.. omw-setting::
   :title: skyclouds
   :type: string
   :default: meshes/sky_clouds_01.nif

   Sky clouds mesh displaying scrolling cloud textures.

.. omw-setting::
   :title: skynight01
   :type: string
   :default: meshes/sky_night_01.nif

   Sky stars mesh used during night if skynight02 is not present.

.. omw-setting::
   :title: skynight02
   :type: string
   :default: meshes/sky_night_02.nif

   Sky stars mesh used during night, takes priority over skynight01.

.. omw-setting::
   :title: use vertex buffers
   :type: boolean
   :range: true, false
   :default: true
   :location: :bdg-success:`Launcher > Settings > Visuals > Performance`

   Keep the geometry of models in vertex buffers instead of display lists.
   Some drivers take long to build a display list, which shows as a hitch when new models come into range.
   Average performance may be better or worse depending on the driver; turn this off if it is worse.
   The sky models keep using display lists. Skinned and morphed models already use vertex buffers while animated.
   Takes effect after a restart.

.. omw-setting::
   :title: use vertex array objects
   :type: boolean
   :range: true, false
   :default: false
   :location: :bdg-success:`Launcher > Settings > Visuals > Performance`

   Also give the geometry of models a vertex array object each, which can lower the processor time of drawing.
   Has no effect unless "use vertex buffers" is on.
   Not used for the sky, groundcover, merged objects, or skinned and morphed models.
   Worth trying when the processor limits the frame rate, for example in busy towns.
   Turn it off if the frame rate drops, or if models flicker, look distorted or are missing.
   Off by default because it has only been tested with AMD graphics cards, and a very low frame rate was reported
   with an NVIDIA card while both this and "use vertex buffers" were on.
   Takes effect after a restart.
