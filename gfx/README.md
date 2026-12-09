# learning graphics the right way

we want to learn how to draw a triangle to a screen by hand. invoking pair and doe modes. why by hand? because doing it thay way allows your brain to form paths on how to do it taht leave you understanding the fundamentals better, then you can solve problems better.

what is our stack for learning this stuff? well I'm kind of done with Rust for gamedev, tbh I never even used it to make a game, I used bevy to make paleomap3d which is a low complexity (imo) 3D scene. The problem with rust for anything that is user interactive is that the compilation speed means that you cannot iterate quickly as a human. I want to be able to use the application I am making quickly after making a change. HTML+CSS+JS work fine for thisso do fast compiling languages.

https://loglog.games/blog/leaving-rust-gamedev/

What language exactly? Well for graphics what matters is using a language to call a graphics api that uses a specific shader language to "shade" the pixels. You kind of pick two here. Right now we have quality access to Metal for apple silicon. Vulkan for everything else? WebGPU is nice because it is hardware agnostic and abstracts that stuff away, but based on all the learning I have been doing from Sebastian Aaltonen's NoGraphicsAPI talks and blog, it is outdated by about 10 years. But maybe being outdated is good, because then it can run on anything?

The style I like graphically: Low polygon count, medium detail, simple texturing if any at all, with extreme high quality lighting, which means nothing without quality PBR.

## current projects

- hockey3d
- paleomap3d
- starmap (star wars galaxy map interactive)
- mecha 2d prototype for a shmup
- 3space guis: ompgui bg
- wine?
- neophyte

--- 

## notes
what does it take to draw a triangle? well it has 3 points in some coordinate space, giving it clear geometry. the whole idea of 3D graphics first comes down to projecting it on a 2D screen. A triangle is the most simple 3D shape and is the building block for more complex meshes. Video games always talk about polygon count, but all those polygons are made up of triangles. So a mesh is some data that holds information about a bunch of small triangles.

So there we go small roadmap: 2D Triangle, 3D Triangle via projection. 3D Mesh made up of Triangles. But first? How do you render even one pixel to a screen? What is a screen even? How does one get render context? There is a whole stack of abstractions you need to get through to get to this part.

### the render stack
My initial understanding is something like this, but I might be wrong.
Screen -> Display Adapter (HDMI) -> GPU(A lot goes on here) -> Driver -> GraphicsAPI -> *[Your Program]* -> Native Window?



