Mesa's OpenGL, the fallback
===========================

Snake needs OpenGL 3.3. When the graphics driver of this computer does not
offer it (a virtual machine without 3D acceleration, Remote Desktop, a card
running on "Microsoft Basic Display Adapter"), the game starts again with the
OpenGL of these files. It then draws with the graphics card through DirectX 12
or Vulkan when it can, otherwise with the processor (slower: the game then
uses its low quality).

To use them from the start, set the environment variable SNAKE_MESA_GL=1.
The game never uses them when the graphics driver works: they can be deleted.

  opengl32.dll, libgallium_wgl.dll   Mesa 3D, https://www.mesa3d.org
                                     (MIT license), built for Windows by
                                     https://github.com/pal1000/mesa-dist-win
  dxil.dll                           Microsoft's DirectX shader validator,
                                     shipped with those builds (for the
                                     DirectX 12 path)
