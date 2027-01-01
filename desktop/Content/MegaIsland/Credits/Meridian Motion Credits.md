# Meridian Island character performances

The 18 island residents were generated from the [MPFB anatomical model, morph targets and weighting data](https://github.com/makehumancommunity/mpfb2/tree/30c159e4632ce72a6c0c6ec9650987cf432608cc) and the [MakeHuman Community system pack](https://static.makehumancommunity.org/assets/assetpacks/makehuman_system_assets.html). The source artwork is [CC0](https://github.com/makehumancommunity/mpfb2/blob/30c159e4632ce72a6c0c6ec9650987cf432608cc/LICENSE.md). The island adaptations include character-specific facial and body proportions, fitted garments, teeth and tongue, iris textures with procedural pigment and vessel detail, individually fitted brow and lash ribbons, generated hair cards and loose fibres, 27 facial expression and gaze targets, convex corneas, individual facial detail maps, eye and skin shading, an articulated skeleton and fitted toe and heel contacts.

## Island motion bank

The Teo and Mara skeletons use 72 selected motion intervals each. Motion capture by the Carnegie Mellon University Graphics Lab, converted to BVH by Bruce Hahne. The original source catalogue and licence information are under `assets/mega-island/animations/cmu/`. The island adaptations sample the recordings at 60 Hz. They combine the recorded body and arm motion with anatomical limits, hand posing, leg inverse kinematics and cyclic transitions. The facial movement is generated separately from the voice tracks and game state.

## Original Meridian library

Motion capture by the Carnegie Mellon University Graphics Lab. The database was created with funding from NSF EIA-0196217. Carnegie Mellon permits use of the motions in games including commercial games. Bruce Hahne converted the AMC recordings to BVH. [Carnegie Mellon Motion Capture Database](https://mocap.cs.cmu.edu/) · [Conversion and original terms](https://github.com/una-dinosauria/cmu-mocap/blob/09a07f54f3bbb58797325f009282d0b2048a2871/READMEFIRST.txt)

The seven original street characters use 72 phrases each from the Meridian library of 224 motion phrases. They have sixteen walks, sixteen idles, and eight phrases each for conversation, greeting, workshop jobs, counter service and dancing. The movement was retargeted and grounded to each character’s proportions and compressed into Unreal animation sequences. Walks retain measured stride periods and two foot-contact events. Stationary performances use captured standing support where needed to keep the feet under the character. The additional pedestrians use one walk and one neutral idle each.

Credits for the original street models and original city figures appear in the desktop Asset Credits.

The Microsoft Rocketbox assets include the `female-adult-01` avatar, the `dog-beagle-01` avatar and the `f-idle-neutral-01` animation. The desktop game adapts the avatar and its idle to the resident skeleton, and animates the beagle in Blender. [Microsoft Rocketbox](https://github.com/microsoft/Microsoft-Rocketbox) · [GLB avatars](https://huggingface.co/datasets/codepawl/rocketbox-avatars-glb) · [GLB motions](https://huggingface.co/datasets/codepawl/rocketbox-motions-glb)

## Microsoft Rocketbox MIT License

Copyright (c) 2020 Microsoft

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
