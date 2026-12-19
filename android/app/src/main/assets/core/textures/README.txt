PointLight2D.bmp

This is a generated HPL1-compatible radial attenuation texture for the 2D
normal-mapped lighting renderer. It is included because the public source
archive did not include the original binary asset. The white center fades
smoothly to black at the edge and is sampled from the red channel by
BumpSpec2D_Light_fp.frag.

The CMake post-build asset copy places this file at:
  <executable directory>/core/textures/PointLight2D.bmp
