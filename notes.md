# glade

art direction and mechanics in flux, must complement each other. A cybernetic dialectic of feedback that pushes the player forward in terms of progress.

## art direction
Ray and path tracing in WebGL2 because we are using raylib.

The lighting is high quality. Good lighting makes the world feel real. We want to be dynamic and procedural with our scenes so we can't rely on baked in lighting. Maybe some kind of ambient lighting could work in some areas, maybe some complex small rooms can be baked in. Ultimately low end ray tracing is the way to go.

Surfaces use PBR, because it is the best way to make surfaces interact with light. 

No textures, or very few, because textures are a large part of a game's payload size. Procedural textures can be computed on the fly with math in place of texture data. If we do use textures we could stick to 256x256 or 512x512. The PS2 era was played on 480p type TVs, typically CRT, that effect made the low res textures look fine, everything else was low res too. Modern monitors are at a minimum 1080p, everything is crisp so low res textures can end up looking bad if not properly handled.

low poly models are the way to go, our lighting engine means we have limited triangles to work with

The meshes should have PS2-level polygon fidelity. For characters that can be in the 6000 polygons range. The PS1 and N64 were around 600+ so there is an OOM of difference. We can explore the range between them, we don't have much use beyond 6000 tbh that is too much detail.

Stripping down the art of the game to its most base components means that extra emphasis will be put on the feel of interacting with the world. Literally the game play feel, the movement and combat systems.

Concretely: 2026 late AI releases have made it possible for fucking XQC to make games by yelling at agents. You see demos of super high fidelity slop games made by people with no focus just ship for views to spam the feed. It is basically PR for the labs, whatever. Anyway the point being that high fidelity art demands a high level of care, the more realistic a game looks the more it has to actual operate realistically, you can't be forgeting to put the right splashes in the water or animations for shooting light bulbs. All of this is nonsense and takes a studio like Rockstar, 8 years to make GTA 6 and of course it looks fantastic cause they are damn fine artists who GIVE A FUCK. Among a sea of 1s visual attention bullshit a low fidelity game will pop. Add quality underlying systems and boom.

What is deadlockconfig.com doing to deadlock? Their style removes textures from a lot of the map. This is interesting and validates our idea.

motion from an nvidia skeleton? https://nvlabs.github.io/motionbricks/
take their skeleton and base our character on it

the hands are what is important for the animation

old 90s 3d renders for edm music 

## mechanics
combat serves movement and movement serves combat.

rhythm is combat+movement in dance, emanate the sense of flow

128 tick simulation, 128 bpm

### movement
first person with deadlock style movement
dash
slide
wall jump
double jump
dash jump
bunny hop
mantle slide
other tech

movement tech I find fun in other games
khop from cyberpunk 2077 release day build, a glitch in how you use the kerenzikov cyberware.
rocket jump (only possible if you have a rocket launcher)
ultrakill dash jump (similar to deadlock) + slide jump (chain crouch slide into jump to bunny hop) wall hold (ninja)

is it possible to do slow motion powers in a multiplayer (1v1)

go through walls, cap movespeed at x and make dash break that cap by 1 and then if player > speed cap, then phases through objects.

### combat

dagger that you throw and it comes back to you (cyberpunk style)

## sound

### music
piano, drum and bass, edm
strudel? low asset math/code based soundscape?

### effects
how do we generate sound effects in a simple way? just pure mathematical wave forms?

---

## fantasy
https://www.youtube.com/watch?v=G34RFzc-FuQ
https://www.youtube.com/watch?v=oMHB3GD8bR0
https://www.youtube.com/watch?v=O1tIQIp2vf0
https://www.youtube.com/watch?v=IDqd06cECQ4

cyberpunk throwing knives + movement build. very fun to play as a cyberninja. stealth and lethality, insanely fast, parkour around. Knife spinning animations are pure juice.

for this we need to render hands and the knife flipping animations.

https://research.nvidia.com/labs/sil/projects/kimodo/docs/key_concepts/skeleton.html

we can use the kimodo full soma skeleton with 77 joints, where most of the extra joints are in the hands. 
