# ReShade files shipped with SkywardRecomp

A small starter set, copied into `reshade/` under the data root the first time a version of it is seen (never over a
file you already have; delete what you don't want, it stays deleted until the set's version changes). Every file below
is under the MIT license, and each shader keeps its own copyright and license text at the top of the file.

| File | Author | License |
|---|---|---|
| `shaders/Glamayre_Fast_Effects.fx` | Robert Jessop (Glamarye Fast Effects 6.4.1) | MIT, Copyright 2022 Robert Jessop |
| `shaders/Deband.fx` | Niklas Haas (haasn), ported to ReShade by JPulowski | MIT, Copyright (c) 2015 Niklas Haas |
| `shaders/CAS.fx` | AMD FidelityFX CAS, ported to ReShade by SLSNe, optimized by Marty McFly | MIT, Copyright (c) 2017-2019 Advanced Micro Devices, Inc. |
| `shaders/ReShade.fxh`, `shaders/ReShadeUI.fxh` | SkywardRecomp, written for this project against ReShade's documented include interface | MIT, see the repository `LICENSE` |
| `presets/SkywardRecomp_Subtle.ini`, `presets/SkywardRecomp_Glamarye.ini` | SkywardRecomp | MIT, see the repository `LICENSE` |

The presets are not Henriko Magnifico's. His presets and shaders come with his download and are installed with
**Install from zip...** / **Install from folder...**; a pack that brings its own `ReShade.fxh` replaces the one here.
