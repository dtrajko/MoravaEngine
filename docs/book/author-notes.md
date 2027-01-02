# Author's notes for the book

Everything the author has said about the book, so that nothing is lost. This file is **not a chapter**: it is the raw material the
author's boxes are made from, and the record of what was decided and why.

How this file is kept:

- The notes say what the author said, in the first person, with the grammar and spelling corrected. Nothing is added to them.
- New comments about the book are added here, with their date, in the pull request that follows them. Nothing is removed: a later
  comment that changes an earlier one is added beside it.
- A text for the book is written from these notes, and it goes into a chapter only after the author has confirmed its final form.
- Sections 4 to 6 (proposed texts, questions, sources, ideas, checks) were written by Claude.

Contents: [1. The author's story](#1-the-authors-story) · [2. What the book should be](#2-what-the-book-should-be) ·
[3. Decisions in short](#3-decisions-in-short) · [4. Proposed texts, not confirmed](#4-proposed-texts-not-confirmed) ·
[5. Open questions](#5-open-questions) · [6. Sources, ideas and things to check](#6-sources-ideas-and-things-to-check)

## 1. The author's story

My personal views and thoughts will take the form of short sentences, with the media that influenced me in the 80's (when I was a kid)
and the 90's (my teenage years), and the people I consider heroes, whose work influenced me. *(December 23, 2026)*

### The first attempt: a hill in BASIC

*December 23, 2026*

> I fell in love with computer graphics after a failed attempt to create a basic, black and white 3D wireframe in the BASIC language. It
> was on a computer that my father, a math teacher in a primary school, had borrowed from the school to work on from home.
>
> The 3D wireframe looked like the maximum of a 3D function, or a single hill of a terrain. It was a picture in a magazine, surrounded by
> the BASIC code that was supposed to draw it on the screen.
>
> I failed: the BASIC code didn't run, and that was a huge disappointment for me. But since then, the fascination with computer graphics
> has never left me.

### Why my own engine

*December 23, 2026*

> That's the reason why I want to build my own game engine instead of using Unity or Unreal, engines made by someone else. I want to know
> how it works under the hood, and not just use an engine to create a game. That is also something I would like to do, but not with the
> same passion as creating a renderer or other parts of a game engine.

### Science fiction, magazines and computers of the 80's

*December 23, 2026*

> The 3D wireframe graphics also fascinated me because I was a great fan of science fiction, of the series and movies of that time: Star
> Trek, Star Wars, Alien, Max Headroom, Back to the Future and others, and of all those special effects with computer graphics on the
> screens of spaceships, futuristic cars and planes.
>
> I would also like the book to mention the computer magazines that were available in Serbia (Yugoslavia) in the 80's:
>
> - Računari
> - Galaksija
> - Moj Mikro, and others
>
> and the computers that my father borrowed from his school to work on from home:
>
> - Galaksija
> - ZX Spectrum, the one with 48 KB of RAM and the one with 128 KB
> - Commodore 64, and others

*December 25, 2026*

> Blade Runner definitely belongs to these films. "All those moments will be lost in time, like tears in rain."
>
> Terminator 2 as well, although that's the beginning of the 90's. There are a lot of cool graphics and CGI in it, and it was a big influence
> on me. Remember what the Terminator's HUD looks like, with "Human casualties: 0.0" and so on
> ([a picture](https://www.looper.com/img/gallery/these-things-happen-in-every-single-terminator-movie/we-always-get-a-machines-point-of-view-1794232273.webp)).

(The author also sent [this picture](https://images.squarespace-cdn.com/content/v1/57e05e534402434aa0f846c2/1503879318193-8PF9650GFN12W36EL83W/t223.jpg?format=750w): the T-1000 rises out of a checkered floor, all chrome.)

> That rendering is not real-time. It takes a farm of servers rendering frames for months. In a game engine we are doing a similar thing and
> achieving similar quality, but now in real time, and all of it with PBR, IBL and the other cool techniques from the Hollywood CGI studios,
> such as Pixar, Industrial Light & Magic, DreamWorks and other prominent ones.
>
> That story should definitely be in the book: real-time rendering on the GPU for games, versus offline rendering in the Hollywood studios.

### Heroes

*December 23, 2026*

> Heroes from the 80's, just to name a few, the most important ones:
>
> - Voja Antonić, creator of the Galaksija computer
> - Dejan Ristanović, editor of the magazines Galaksija and Računari
>
> And definitely from the 90's:
>
> - John Carmack and John Romero
> - Tim Sweeney

### The ZX Spectrum, and building computers in Yugoslavia

*December 23, 2026*

> I'm pretty sure the hill program failed on a ZX Spectrum 48K, the one with rubber keys and a lot of shortcuts printed around them.
>
> It's also worth mentioning that people in Yugoslavia had to build their own computers, because it was extremely complicated (even
> forbidden) to import a computer such as a ZX Spectrum or a Commodore. That's why Voja Antonić created the Galaksija.
>
> I would also like to mention that I was fascinated by a ZX Spectrum game, Indiana Jones and the Last Crusade. Its graphics were
> fantastic, at least to me, although they weren't 3D and had almost no colors: they were basically monochrome, mostly cyan.

### The magazine article, found again

*December 23, 2026, about Računari, October 1985, pages 47 to 49*

> I think this is it. I'm not 100% sure that's the article, more like 98%.
>
> [A picture from a MathWorks advertisement of 1985](https://nhigham.com/wp-content/uploads/2017/03/sinews-1985-18-2-mathworks_ad.jpg)
> shows something similar to what I saw in the magazine. But the graphic from Računari is way cooler. We should definitely recreate the
> example from Računari, and definitely not the Matlab one.
>
> There should be some text around the picture of the modern example: "2026: Look Ma, no hands!"

### The magic of typing it in

*December 23, 2026, about typing in every line and 466 bytes of hex by hand*

> There was some magic in that, you know? You really had to earn the gratification, the prize of looking at the final result of your hard
> work.
>
> That was the magic of the 80's, and the reason why people of my generation remember them with nostalgia.

### Why this engine

*December 25, 2026*

> I wanted to build my own engine because that's what I like. I like building engines, working with shaders, pipelines and swapchains, and
> using matrices for the model, view, perspective and world transformations. I like working with translations, rotations and scaling.
>
> Obviously, I like working on engine features more than working on games, gameplay and stories. I like building games too, because the
> final product matters the most, but I also enjoy the process of creation.
>
> I started with Java, with ThinMatrix's YouTube tutorials, and under the influence of Minecraft and Notch (the popular tech stack Eclipse,
> Java and OpenGL). Then, one day, I decided to try myself in the arena of the big boys: Visual Studio solutions and projects, first C++
> with OpenGL, then C++ and Vulkan. So building game engines also goes along with my great wish to learn the languages that are important in
> the industry: Java, then C++.

### The Cherno and ThinMatrix, from Java to C++

*December 25, 2026*

> I also want to mention The Cherno (Yan Chernikov) and his YouTube series about building a game engine. His choice was Visual Studio, C++
> and OpenGL, and that tech stack suited me perfectly at the time. I also followed The Cherno during his Java game development series, at
> about the same time as I was learning from ThinMatrix. I was working in Java, but I understood that Java is not the perfect choice for
> building games, and that C++ offers much better control and much better performance.

### What I learned from

*December 25, 2026*

> I loved the book "3D Game Development with LWJGL 3" and its source code examples. I learned really a lot from it, and I think it's one of
> the best books for learning game and graphics programming.
>
> Joey de Vries is also one of my greatest influences, with his website [learnopengl.com](https://learnopengl.com/). I tried all the
> examples from this website, and I learned a lot of OpenGL, C++ and GLSL programming from its articles and examples.

### Vulkan

*December 25, 2026*

> I was really impressed when Vulkan came out and I learned that it existed. Its superiority over OpenGL, as a modern graphics API of the
> next level, had an almost supernatural effect on me. It offered much better control over the GPU hardware. It offered maximum control and
> flexibility, but at the same time it required more effort and responsibility from the developer.
>
> Vulkan requires 2000 lines of code just to display a triangle, while in OpenGL you could do the same with 10 to 20 lines. But that's just
> because OpenGL hides the implementation details from the developer, and takes many things as conventional. Vulkan, on the other hand, is
> extremely explicit, and nothing is taken for granted: everything needs to be specified.

(The numbers of lines are from memory; for the counted ones, see [section 6](#6-sources-ideas-and-things-to-check).)

### Why the book must go further

*December 25, 2026*

> The problem with Vulkan is that there isn't enough material to learn from. Sascha Willems' examples are great, but they are very small and
> atomic: only isolated examples, not an entire game engine. Brendan Galea's YouTube series is great, but it takes you only to a certain
> level and then stops. There are also courses on Udemy, but all of them are for the beginner or medium level. There are no good advanced
> resources for Vulkan. When I got to a certain level, I had the feeling that I was on my own, and it was hard for me to continue.
>
> And that's why this book: it needs to take the reader from that medium level all the way to a fully featured game engine that can be used
> to build and publish a game.

### Why this book

*December 25, 2026*

> I want to write this book as a way to understand the internals of my engine better: how everything works, and how the pieces fit together.
> What is the best possible way to organize the code of an engine? What is the best way to prepare data on the CPU side, and to read or
> write it on the GPU side?
>
> But the most important thing is to help someone who is starting this journey of building games or game engines, and to give them the best
> and easiest way to enter the realm of computer graphics programming.
>
> There are many other books on this subject, but this book should be done the way I think is the best way to learn things. It should be the
> book I wish I'd had when I started learning graphics programming.

### Why an RHI of our own, and not NVRHI (chapter 15)

*December 25, 2026*

> What I wanted was a universal abstraction layer, common to all modern graphics APIs, such as Vulkan, DirectX 12, Metal and WebGPU.
>
> I wanted to avoid the limitations that NVRHI introduces. With our own RHI we get more freedom: more flexibility to add platforms and
> graphics APIs, and more flexibility with framebuffers and the swapchain.
>
> I did consider NVRHI, but after serious consideration we decided on our own, more flexible solution. Learning mattered the most, then
> control (flexibility). Knowing how much work it was, would I do it again? Yes, definitely.

### How the CPU and the GPU talk to each other (chapter 1)

*December 25, 2026*

> This is how I imagine things: CPU <-> RAM <-> VRAM <-> GPU.
>
> The CPU and the GPU communicate through RAM and VRAM. That's how they share information, and how the CPU sends commands to the GPU.

### Film studios, games and Terminator 2 (chapters 22, 29 and 48)

*December 25, 2026*

> I definitely forgot DreamWorks. I'm not very familiar with the others you mentioned. But that story should definitely be in the book:
> real-time GPU rendering for games versus offline rendering in the Hollywood studios.
>
> It is also worth mentioning that the game industry now has a larger revenue than the movie and music industries combined (worth
> fact-checking).

On the result of the check, that games earned about three times as much as the other two together:

> There you go, the game industry is even larger than I thought.

> I would like all those "fun facts", such as the cubes and RenderMan, that you found and mentioned to be in the book. I think that's cool.

On the chrome balls on the checkered floor, drawn with the engine:

> You are reproducing the scene from Terminator 2 for the book? That's very cool :) I love your renders.

> Check these too: [the walk out of the fire](https://vfxblog.com/wp-content/uploads/2017/02/ilm_terminator2.jpg), [the face in the floor](https://vfxblog.com/wp-content/uploads/2017/08/floor.jpg),
> [the helicopter](https://vfxblog.com/wp-content/uploads/2017/08/ilm_terminator2_b.jpg), [the steel mill](https://vfxblog.com/wp-content/uploads/2017/08/terminator_2-bg_-5.jpg).
> That was 1991, 35 years ago!
>
> That was a revolution in special effects and computer graphics. A major breakthrough. Another popular movie with CGI is Spielberg's
> Jurassic Park. It is worth mentioning, but I don't like that movie that much.

On the scene `Scenes/Chrome_and_Checkers.mscene`, opened in the editor:

> And I can detach the editor camera and move it around the spheres in the room. That's so cool.

> Imagine if we could make an animation of a human figure emerging from the black and white floor. That would be cool, but I don't think it's
> worth the effort.

(Not planned, then. If it is ever wanted, Claude's idea for a small version: only a face, made as a grid of heights like the hill from Računari and
raised slowly out of the floor.)

(The four pictures belong to the film's makers, so the book describes them and doesn't print them.)

### Why there is a GPU at all (chapter 1)

*December 25, 2026*

> We should add a short explanation: the CPU can't process the data alone, because it isn't made for that. That's why we need the GPU, to split
> the work and distribute it to parallel pipelines.

(In chapter 1 as a paragraph of its own; the author confirmed the text.)

### What else a GPU is good for (chapter 26)

*December 25, 2026*

> I would like to mention in the book how versatile the GPU is, and how it can be used for many, many other things besides games and computer
> graphics. It's great for math and physics, because it contains tensors and can run calculations with matrices and vectors. So it's great
> for running LLM operations, and the Transformer architecture depends heavily on the parallel processing of GPUs. It's also great for
> running proof-of-work algorithms, so GPUs were used for years for crypto mining (Ethereum) and so on.

(In chapter 26 as "Not only games"; the author confirmed the text. A tensor is the data; the units that calculate with it are the tensor cores.)

### Synchronization (chapter 12)

*December 25, 2026*

> I would like us to explain in the book everything related to synchronization between the CPU and the GPU, and inside the GPU: things such as
> fences, semaphores, syncing frames and so on, all those things made available to programmers in modern graphics APIs such as DX12 and
> Vulkan. There should be diagrams and good examples that help people understand how those concepts work.
>
> I find that aspect of graphics programming the most complicated and the hardest to understand. If we manage to explain those concepts well and
> make them approachable to beginners, that would be a great win for the book.
>
> The existing diagrams are already very good and useful.

### Examples from the real world (the whole book)

*December 25, 2026*

On chapter 1: "A sports car brings one person to the next town in 30 minutes. A bus needs 60 and brings 50 people. The car has half the latency,
the bus 25 times the throughput."

> I love it. That's how complex concepts should be explained to beginners: with good examples from the real world. We need as many
> explanations like this one as possible.

> I definitely need to read all the material first, and try to learn all the concepts in it, before I can give more useful comments.

### A printed copy (the whole book)

*December 25, 2026*

On the link "further down" in chapter 1:

> Unfortunately, if we decide to publish a printed copy, we can't use those links, and we would need a different method for referencing
> remote paragraphs in chapters.

## 2. What the book should be

### The idea

*December 23, 2026*

> The book should explain all the different ways in which the CPU and the GPU communicate: how the CPU prepares and writes buffers, how the
> GPU works with those buffers in shaders, and what the graphics APIs (Vulkan, DirectX 12, Metal and others) have in common and where they
> differ, with examples from this game engine.
>
> It should include all the other technical elements of the engine too (scripts, player, audio, animation and so on). The general idea is to
> explain the inner structure and the data flow between the CPU and the GPU to anyone who would like to learn more about graphics
> programming and building game engines, like myself.
>
> All existing parts of the engine should be covered, in more or less detail (yet to be determined). "How does a piece of data get from the
> disk to the screen?" is the perfect question. And the other way round: how a mouse click on the screen finds its way to the clicked
> object, using ray tracing. Also the transformations: view matrix, projection matrix, model space, world space, screen space.
>
> HTML pages, well structured, with an up-to-date table of contents. The book should have my personal views and perspectives on building
> this engine.

*December 23, 2026*

> We render vertices, triangles and polygons, normals, tangents, bitangents, bounding boxes and colliders. I want all of it covered and
> explained in the book: why we need the TBN matrix and how it's used, how PBR and IBL work. I would also like animation covered: bones, and
> bone matrices in the animation shaders. Basically, every interesting aspect of this game engine should be covered and explained to the
> reader.

### The book and the engine grow together

*December 23, 2026*

> Ideally, we should work on the engine's features and explain them in the book in parallel. The book should progress and grow with the
> engine.
>
> For now, some basic structure and foundation in `docs/book`: a modest start, nothing too ambitious. We can put the work on the book aside
> and contribute to it from time to time.

### How the personal part is made

*December 23, 2026*

> My answers to questions such as "Why did you start building your own engine instead of using Unity or Unreal?" will be a part of my
> personal perspective in the book. I don't want the raw material added directly to the book, but only after we agree on the final form and
> substance, and I confirm the final text.

*December 25, 2026*

> I would like all my comments related to the content of the book saved in long-term memory, in a file beside the book, under Git. I wouldn't
> like some of them to be saved only in short-term memory and lost in time.
>
> They shouldn't be saved literally in my own words: fix at least the grammar, and save them in proper English.

### The hill as an example that finally works

*December 23, 2026*

> The program that didn't run back then could return in the book as a small example that finally works: a fantastic idea. Written in the
> style of that computer's BASIC, next to the modern version: that would be simply fantastic.

### The Serbian version

*December 23, 2026*

> We could also maintain a copy of the book in Serbian. I would like to publish both versions at approximately the same time, and I would
> like to know how it sounds in my mother tongue. In Latin script: Cyrillic is too much hassle.
>
> By default, technical terms stay in English. We won't translate them unless I specifically ask for a certain term to be translated.
>
> The plural of technical terms follows English grammar, not Serbian: "Textures i samplers", not "Texture-e i sampler-i"; "bones, weights i
> bone matrice"; "colliders, likovi, ragdolls, vozila". Someone might say that "teksture" and "sempleri" sound better, but let's keep it
> simple for the start.
>
> After reading the first page: it reads quite well. Not perfect, but very good. For now, "Vi" (the polite "you") is fine.

### References

*December 23, 2026*

> I think we should have a References section, and maintain it as needed.

### Platforms and stores (chapters 47 to 49)

*December 24, 2026*

> I think we should add a chapter that covers the most popular gaming platforms, and how the graphics APIs relate to them: desktop PC, Sony
> PlayStation, Xbox, Android phones, iOS phones, web browsers, and many more, such as Nintendo.
>
> Readers should get a general idea of what is required to make their game run on a specific platform. For example, mobile games have a
> completely different input system and UI, because there is no mouse and no keyboard, only a screen of six inches or so that responds to
> taps.
>
> Related to that, the game stores should also be covered: Google Play, the Apple App Store, Steam, Epic Games, the Microsoft Xbox store, the
> Sony PlayStation store, the Nintendo store and the Ubisoft store, and what is required to publish a game there. We won't go into too much
> detail: just the basic information about what a game engine must have for it.
>
> About consoles we use only public information.

### Android (chapter 48)

*January 1, 2027*

> Please consider adding one or more Android chapters to the book, as soon as it makes sense.
>
> How is the swapchain implemented on Android? How is it different from a desktop swapchain?

(The chapter's table "The swapchain on a phone" answers the second question.)

> Why do we use 8 or 9 swapchain images on the Redmi if it runs at 2 to 4 frames per second? I can't imagine that we are going to need more
> than 3 there, just as I can't imagine more than 120 frames per second on it, where 120 Hz is the screen's refresh rate.

Done: measured on the phone, the smallest number Android allows is 7, and the engine now takes just those. The chapter says why not 3.

### Heat, and the signature that was refused (chapter 47)

*January 1, 2027*

> "A PC has fans. A phone has its back." We experienced throttling too, while playing Outpost on the laptop. The GPU's temperature goes above
> 90 degrees Celsius, and its frequency drops from the normal 1900 MHz to 130 to 140 MHz.

Done: the laptop's story is in the section "Heat".

> "Packed into an app, the same file was refused." When did we build the engine as an app for iOS?

Done: we didn't. The box now says that it was a macOS program, and that macOS calls those apps too.

### Where the book can be read

*December 24, 2026*

> The links in the README to the guides and the book aren't ideal, because they open the raw HTML code and not the rendered page. We'll keep
> them as they are. Probably the only way to see the rendered page is to download it and open it in a browser. GitHub Pages is a premium
> feature, so I won't use it.

### The limits of the engine

*December 25, 2026*

> The known limits of the engine can be described in the book until we fix them.

### Title and subtitle

*December 24, 2026*

> Instead of "From Disk to Screen", I would like us to consider this title: "From Ideas to Light Rays", with the subtitle "The Art and
> Science of Computer Graphics and Game Engines".

*December 25, 2026*

> For the subtitle, I'd use "How Computer Graphics and Game Engines Work", because it's more informative, more down to earth, and more useful
> to readers. The title is "From Ideas to Light Rays". "From Disk to Screen" can stay somewhere, as a subtitle, a chapter's title or
> anywhere suitable.
>
> Chapter 1 is called "Two processors: the CPU, the GPU and the memory in between them".

*December 25, 2026, later that day*

> I think we should merge "How Computer Graphics and Game Engines Work" and "From disk to screen": either "From disk to screen: How Computer
> Graphics and Game Engines Work", or "How Computer Graphics and Game Engines Work, from disk to screen".

### Which GPU, and what can it do?

*December 25, 2026, for a new chapter and for the engine*

> Do we have a chapter about querying the device and finding out what it is capable of? How many devices does the machine have, and what can each
> of them do? An integrated graphics chip and a separate GPU may live together in the same machine, a desktop PC or a laptop. The devices should
> be ranked, and the more capable one used. I think we need more of this both in the book and in the engine. We can't use ray tracing if no
> device supports it. We can't run Vulkan if no device supports Vulkan. And we can't use a modern API if there is only an old graphics card
> without support for modern APIs.
>
> This is an important part of running a game on as many platforms as possible, and it needs very special attention, in the engine and in the book.

### The main goal: as many devices as possible

*December 25, 2026*

> One of the main goals, if not the main goal, is to make games that run on as many platforms as possible: from high-end machines with the latest
> hardware to older machines with old GPUs that only know older versions of OpenGL, machines without a dedicated GPU, and low-end laptops with
> integrated graphics. Game consoles and mobile phones belong here too. In the future our engine should support them as well, and create games
> that can run on as many devices as possible.
>
> Of course, some older platforms are not worth supporting. If the cost is too high, we decide that it isn't worth the effort. But if the cost is
> not high, and it lets our games run on many more devices, then it is.

### A chapter about shaders

*December 25, 2026, for a later version*

> I think we need a dedicated chapter about shaders: why they exist, the history of shaders and shader languages, the different types of shaders,
> how they fit the stages of the pipeline, and how the different types can be used.
>
> I really enjoyed the DirectX 11 tutorials, and how things are different from OpenGL: the pixel shader and the fragment shader, and things like that.

### Appendix A: the teachers and the firsts

*December 25, 2026, for a later version*

> Appendix A should be much shorter. It can keep when an API or an interesting technology first came into the engine, such as PBR, IBL or ray
> tracing. It should also keep the influences: ThinMatrix, Joey de Vries, The Cherno, PardCode and the others. I feel grateful to them all, and I
> want them mentioned in the book.

### Corrections of the text

*December 25, 2026*

> Chapter 2: "Read the second row, not the first." should be "Focus on the second row, not the first."
>
> Chapter 2: is it correct that the CPU prepares frame N+2, the GPU draws frame N+1, and frame N is on the screen?
>
> Chapter 2: "On a 60 Hz screen a frame that needs 17 ms misses its turn at 16.7 and is shown at 33.3." isn't clear enough. Can it be explained
> in more detail?

Done the same day: yes, and the text now says it with frames 102, 101 and 100; the late frame has the bus as its example, and a figure.

### Frames in flight: a section of its own

*December 25, 2026, for a later version*

> I think that "frames in flight" deserve a subtitle and a section within the chapter. It isn't enough to mention them on the diagram and in the text.
>
> "Then the two times add up." needs to be clearer. Without frames in flight, the total frame time is 3.4 ms (the CPU's frame time) + 3.75 ms
> (the GPU's frame time) = 7.15 ms. With frames in flight, it is the larger of 3.4 ms and 3.75 ms, so the total frame time is 3.75 ms.
>
> The caption already said it: "Above, a frame costs the sum: 3.4 + 3.75 = 7.15 ms. Below, it costs the larger of the two: 3.75 ms." Maybe just
> this sentence should be above the diagram.

The sums were moved above the diagram the same day. The section of its own came with the main loop (`#in-flight`).

### Layers

*December 25, 2026*

> Chapter 2: `for (Layer* layer : m_LayerStack)` isn't explained. I'm not sure if it's even used anymore. I assume that ImGui is still a
> layer in our renderer.

It is used, and ImGui is a layer of the editor. Explained in chapter 2 the same day.

### The main loop, events, steps and presenting (chapters 2 and 37)

*December 25, 2026*

> For the book, but also for the engine: the code of the main loop in `src/Core/Application.cpp` is still confusing. I wonder if it can be
> done differently and more simply, so that everybody understands what is going on in these steps. It's also not clear how the main
> rendering pass and the ImGui rendering pass work together, coexist and synchronize.
>
> Did we cover the event queue in the book? If I remember correctly, this is how it works: events are added to the queue in chronological
> order and processed in the same order.
>
> The fixed steps ("At 120 fps a frame brings 8.3 ms, so every second frame runs a step..." and "The rest in the accumulator says how far the
> game is between its last step and the next") are a bit confusing and should be explained more clearly.
>
> The piggy bank: I can't think of a better comparison than that, so it's good that way.
>
> "On Vulkan the engine asks for one image more than the driver's minimum": shouldn't it work the same way on all modern APIs, not just
> Vulkan? Why would we use 3 images in Vulkan's swapchain, and only 2 in DirectX 12 or Metal? Isn't 3 always the sensible number, no matter
> which modern API we use? One for the GPU to draw into, one for presenting, and one spare.
>
> "Which of its versions (detailed or coarse) is enough at this distance": is this about LOD?
>
> "And don't let the game loop catch up after such a frame: steps that take longer than the time they simulate make the next frame even longer."
> This is unclear and hard to understand. It should be clearer.
>
> "Why does the G-buffer prepass come before the ambient occlusion, and the glass after the solid objects?" The reader can't answer this exercise,
> because the chapter doesn't explain it.
>
> `if (acquire)`: we should also explain which conditions must be met for `acquire` to become true.
>
> The present modes (VSync, VSyncRelaxed, Mailbox, Immediate) are hard to visualize. The human eye should see and experience each of them to
> understand the difference. Mailbox seems to be the best one if VSync is off. I would like a test scene for this, too.

*December 26, 2026*

> Chapter 2: the code example of the game loop is too long and complicated. The lines that measure the CPU's time (`CpuStats::Timer stages` and
> `stages.Next`) should be removed. Only the steps that do the work should stay.

Done the same day, in the book only: the engine still measures its steps.

> Chapter 2: is this sentence correct? "Don't mix up two numbers: these are three images that take turns on the screen, but only two frames in
> flight, which the processors work on."

Correct, checked against the code, but it wasn't clear enough. Rewritten the same day; the author confirmed the text.

> Chapter 2: I'm not sure that the sentence "The barrier makes the GPU keep to it." is clear enough. If it isn't, can it be made clearer?

It wasn't: it didn't say what "it" is, or why the GPU needs a barrier at all. The figure's caption was rewritten the same day.

> Chapter 2: I'm not sure that the code of the window pass (from `RecordUserInterface(list)` to `ExecuteCommandList(list)`) will be clear to
> the reader.

It wasn't: it began in the middle of the pass and contained lines that only measure. The example now shows the whole pass, with a numbered explanation; the author confirmed the text.

> Chapter 2: the line with `CpuStats::Add` in the example of the wait should be explained in one sentence. Chapter 12 should use the same
> explanation.

Done the same day, in both chapters. The line stays in the example, because the wait itself is inside it.

> For the book and for the engine: in the section "Still in Draw: the one planned wait" I can see only a Vulkan implementation of the CPU's
> wait. It should be common to all graphics APIs, not only Vulkan, so I think it should be a part of the RHI. Is it a part of NVRHI, for
> example? Does this make sense, and how could it be solved?

Done the same day: the RHI has a method `WaitForFrameSlot`, which the renderer calls at the start of `Draw` on every API. Chapter 2 shows this common
wait, with two baking trays as its example. The ticket of the cloakroom moved to chapter 12, with Vulkan's extra wait for the last frame. That wait stays for now.

> Chapter 2, the last exercise: "Start a game with `--frame-stats 8`, once as it is and once with `--frames-in-flight 1`, both with VSync off.
> Compare the average in the log." Is this clear enough for an average reader?

> `--frame-stats` plus `--frames-in-flight` plus VSync could sound a little intimidating.

It wasn't clear: it didn't say what to type, what the options mean, or where the log is. The exercise now gives two short commands and lets the reader
look at the frame rate with F3; the author confirmed the text. `--frame-stats` is explained in chapter 45.

> I tried the example: the first command gives 110 FPS, and the second one gives below 70.

Nearly the numbers of the chapter's first exercise (111 and 71 fps), which the author found cool. They are in the exercise's answer since the same day.

> Which chapter explains the swapchain? Write a draft of a section about it.

Chapter 2 did, but it didn't say how a swapchain is made, and made again when the window changes. A section about that was written the same day, with three
canvases made to measure for a wall as its example. Since December 27, 2026 it is a part of chapter 13 (see below).

### Swapchain, graphics pipeline and render pass: a chapter for each (chapters 10, 11 and 13)

*December 26, 2026*

> Do we have a diagram that shows how the two frames in flight and the three images of the swapchain are connected? If there is a good alternative
> in existing engines and games, what would that look like?
>
> I would really like to see the swapchain in at least one diagram, if not more. I believe this belongs in chapter 2. But I wouldn't mind if each of the main
> concepts of a modern graphics API had a chapter of its own. Off the top of my head:
>
> - the swapchain, a rather complicated concept, because the window changes its size, the swapchain is made again, three images take turns, and so on;
> - the graphics pipeline;
> - the render pass.

> The word "swapchain" isn't in the table of contents, and I believe it must be. "Render pass" isn't there either.

> The texts don't have to be shown to me before they go into the book. Put them into the book right away.

Done on December 27, 2026: chapter 10 (render passes), chapter 11 (the graphics pipeline) and chapter 13 (the swapchain, with five new diagrams). The texts about
pipelines and render passes came from chapter 9, some about the swapchain from chapter 2. The alternatives are in chapter 13, "When should a frame begin?".

**The chapters have new numbers since then.** The old chapter 10 is 12, and the old chapters 11 to 44 are 14 to 47. On December 29, 2026 a new chapter 16 came in (DirectX 12 and Vulkan), so 16 to 47 are now 17 to 48. The numbers in this file are the newest ones.

### An unclear sentence: which driver? (chapter 3)

*December 26, 2026*

> "Who keeps the books, the driver or you?" I imagine that I'm the navigator in a rally car. The manager of the company that the racing team
> belongs to forces me to keep the books, because the driver can't possibly drive and keep the company's books at the same time.

> What I wanted to say with the rally car is that the sentence isn't clear. The word "driver" isn't clear enough: the reader might imagine the driver of
> a rally car instead of the driver of a graphics API.

Done: the sentence at the top of chapter 3 now says "graphics driver" and asks how much it does for the program, and how much the program must do itself.
The rally car isn't an example for the book.

### The book must keep up with the engine: DirectX 12 (chapters 3 and 15)

*December 29, 2026*

> The book seems to be outdated now. For example, the first diagram, with the caption that starts with "The ways from the renderer to a GPU", shows only
> the Vulkan and WebGPU backends. The DirectX 12 backend is still missing. The same in chapter 15.

Done: both diagrams and their texts show three backends, and every chapter that said DirectX 12 "is not tested here" was checked against the backend.

### An unclear exercise: 133 and 93 frames per second (chapter 15)

*December 29, 2026*

> This question is unclear: "Outpost's base ran at 133 and 93 frames per second. How many milliseconds per frame does WebGPU cost more? What would the
> frame rate be on WebGPU if a frame took 20 ms on Vulkan and the extra time stayed the same?" I can't figure out the difference between 133 and 93 FPS.

Done: the question says which number is Vulkan's and which is WebGPU's, and asks in two steps. The answer shows each step.

### The present modes, seen (chapter 13)

> I really like how this test works. It shows how each present mode feels, and what the eyes see, for each mode and each frame rate.

> The demo works fantastically. With Immediate and a limit of 180, the tearing can be seen very clearly.
>
> But it confuses me that I also see tearing with Mailbox and 180, which I didn't expect. When I switch to Mailbox without a limit, I see no
> tearing. In Mailbox I can see it with 180 and 240, and almost none with 144, 120, 100 and 60.
>
> VSync Relaxed with 180 looks pretty good, no tearing for me.

> What number of images is the best when VSync is off and the game runs at more than 300 frames per second? (January 1, 2027)

Done: the box "A fast GPU without a free image" now says what the number depends on.

The observations about Mailbox are in the book since December 26, 2026 (now in chapter 13), without a reason, because the reason isn't known yet.

After trying the scene `PresentModes` on December 26, 2026. It could become the author's comment of chapter 13, once its text is confirmed.

### The restaurant (chapter 9)

> "The waiter doesn't run to the kitchen for every potato." People don't usually order potatoes in a restaurant. It should be something that is
> ordered often: a bottle of mineral water, or a cup of coffee.

Done on December 26, 2026: coffee, mineral water and soup on one slip. The potatoes that are peeled in the kitchen (chapters 12 and 32) stay.

### Command lists: the deleted buffer (chapter 9)

*December 26, 2026*

> About the exercise "A programmer deletes a buffer right after `DrawIndexed`. In this engine nothing bad happens. Why?" and its answer, "The
> command list keeps a reference to it until the GPU has executed the list. Only the programmer's own reference is gone.": how does this
> work? If the programmer has deleted the buffer's contents, of what use is a second reference to empty memory?
>
> If only the reference is dropped, that's fine. The problem is when the memory it refers to is cleared.

Done the same day: the section `#alive` explains handles and their counter with a shared storage room, and says
what the counter doesn't protect from (overwriting). The exercise no longer says "deletes".

### What the engine doesn't have yet

*December 25, 2026*

> We have a lot of render passes, but which passes that are common in better game engines does MoravaEngine not support?
>
> Eye adaptation sounds cool, and would be nice to have in the engine. Volumetric light and occlusion culling should be on our wish list, too.
> I suppose that occlusion culling could help us with the frame rate, but I have no idea what is needed to implement it.

Eye adaptation is in the engine since December 26, 2026 (chapter 30). Occlusion culling is built too (chapter 27). Volumetric light is still on the list.

### All optimization techniques (a book change of its own)

- January 2, 2027, during the speed work for the phone: "We should cover and describe all the optimization techniques used in MoravaEngine's
  games in the book." The phone's part is in chapter 48 since that day; the rest gets a change of its own.

### The author's boxes (all chapters)

*December 25, 2026*

> Chapter 2: "A place kept for the author's own words: what it was like to see the frame rate jump when the two processors began to overlap."
> I wouldn't know what to write here, because I never experienced a jump of the frame rate as a result of the two processors overlapping.
>
> And "the author's own words": all the words in the book should be my own, because I'm the author. Claude can be the co-author. So it's
> maybe better to say "the author's comment", or something like that.

The boxes are called "The author's comment" since that day, and what stands in an empty one is only an idea. A box without a comment is
removed before the book is published.

## 3. Decisions in short

| Date | Decision |
|---|---|
| 2026-12-23 | The book follows one question, how data gets from the disk to the screen, and the way back from a mouse click to an object. All parts of the engine are covered. HTML pages in `docs/book`. |
| 2026-12-23 | The book grows in parallel with the engine: a change of the engine also updates its chapter. |
| 2026-12-23 | The example from Računari, October 1985, is recreated, not the Matlab one: in ZX Spectrum BASIC, next to a modern version with the caption "2026: Look Ma, no hands!" |
| 2026-12-23 | A Serbian version in Latin script. Technical terms stay English, with English plurals; "Vi" for the reader. |
| 2026-12-23 | Every chapter has a References section. |
| 2026-12-24 | Chapters on platforms and stores, from public information only. |
| 2026-12-24 | No GitHub Pages. |
| 2026-12-25 | Known limits of the engine are described in the book until they are fixed. |
| 2026-12-25 | Title: From Ideas to Light Rays. Subtitle: How Computer Graphics and Game Engines Work, from Disk to Screen. |
| 2026-12-25 | Chapter 1: "Two processors: the CPU, the GPU and the memory in between them". |
| 2026-12-25 | The book tells the story of real-time rendering for games versus offline rendering in the film studios. |
| 2026-12-25 | The fun facts found on the way (the cube of photographs, RenderMan, the stickers on the floor) belong in the book. |
| 2026-12-25 | Every hard concept is explained with an example from the real world first, as many as possible. The model is the sports car and the bus of chapter 1. |
| 2026-12-25 | The book must also work as a printed copy: no reference may depend on a link. |
| 2026-12-25 | The author's comments are kept in this file, in proper English, under Git. |
| 2026-12-25 | The engine's main goal: games that run on as many devices as possible, where the cost is worth the reach. |
| 2026-12-25 | Two new chapters later: shaders, and choosing the GPU. |
| 2026-12-25 | Appendix A becomes short: a table of the firsts and a table of the teachers. |
| 2026-12-25 | "Frames in flight" gets a heading and a section of its own in chapter 2 (done the same day). |
| 2026-12-25 | The fixed steps are explained with a piggy bank (text confirmed); the swapchain with "three images, on every modern API" first. |
| 2026-12-25 | A test scene shows the present modes. |
| 2026-12-25 | The boxes are "The author's comment", not "the author's own words": the whole book is the author's. Claude can be the co-author. |
| 2026-12-25 | Wish list for the engine: eye adaptation, volumetric light, occlusion culling. |
| 2026-12-26 | The swapchain, the graphics pipeline and the render pass get a chapter each, and these words are in the table of contents (done on December 27). |
| 2026-12-26 | New texts go straight into the book. Only the author's comments wait until the author has confirmed them. |
| 2027-01-01 | Android gets a chapter of its own, 48, between the platforms and the stores. The stores are now chapter 49. Touch, scripts and textures on the phone follow with the engine. |

## 4. Proposed texts, not confirmed

Written by Claude from the notes above, for the author's boxes. None of them is in the book. Each waits for the author's changes or yes.

### Contents page: why this engine

> I build my own engine because this is the work I love. I like shaders, pipelines and swapchains. I like the matrices that take a model
> into the world, in front of the camera and onto the screen, and all the moving, rotating and scaling on the way. I enjoy making games
> too, and in the end the finished product matters most. But between a game's story and an engine's next feature, I'd rather work on the
> feature, and I enjoy the making itself.
>
> I started with Java, under the influence of Minecraft and its creator, Notch. Eclipse, Java and OpenGL were a popular combination. I
> learned from two YouTube series at about the same time: ThinMatrix's tutorials and the Java game development series by The Cherno (Yan
> Chernikov).
>
> But I understood that Java wasn't the perfect choice for games, and that C++ offers much better control and much better performance. So
> one day I decided to try myself in the arena of the big boys. The Cherno had a series on building a game engine with Visual Studio, C++
> and OpenGL, and that suited me perfectly at the time. Vulkan came later. Building an engine was also my way to learn languages that
> matter in this industry: Java, then C++.

### Contents page: what I learned from (between the other two)

> Two more teachers belong here. "3D Game Development with LWJGL 3" by Antonio Hernandez Bejarano is one of the best books I know for learning
> game and graphics programming. And Joey de Vries, with his website learnopengl.com, is one of my greatest influences. I tried every example
> there, and learned a lot of OpenGL, C++ and GLSL from them.
>
> Then came Vulkan. When I learned it existed, it had an almost supernatural effect on me. It offered far more control over the GPU than
> OpenGL, and asked for more work and more responsibility in return. A first triangle takes about a thousand lines in Vulkan, and fewer than
> two hundred in OpenGL. OpenGL hides the details and assumes the usual choices. Vulkan takes nothing for granted: you have to say everything.
>
> But I found much less to learn from. Sascha Willems' examples are great, but each shows one technique on its own, not a whole engine. Brendan
> Galea's YouTube series is great too, but it stops at a certain level. The courses I found on Udemy were for beginners or the middle level.
> Past that point I felt I was on my own, and it was hard to go on.
>
> That is why this book exists. It should take you past that point, all the way to a full game engine that can build and publish a game.

### Contents page: why this book

> I'm writing it to understand my own engine better: how everything works, and how the pieces fit together. What is the best way to
> organize an engine's code? What is the best way to prepare data on the CPU, and to read and write it on the GPU?
>
> But the most important reason is to help someone who is just starting this journey, toward a game or an engine of their own. I want to
> give them the best and easiest way into graphics programming.
>
> There are many other books on this subject. This one teaches the way I believe things are learned best. It's the book I wish I'd had
> when I started.

### Chapter 15: why an RHI of our own

> I wanted a universal abstraction layer, common to all modern graphics APIs: Vulkan, DirectX 12, Metal, WebGPU and others. I
> considered NVRHI seriously, but decided on our own, more flexible solution. I wanted to avoid the limitations NVRHI brings. Our own
> RHI gives us more freedom: to add more platforms and more graphics APIs, and to handle framebuffers and the swapchain our own way.
> What mattered most to me was learning, then control. Knowing how much work it was, would I do it again? Yes, definitely.

## 5. Open questions

Asked by Claude. The author will answer when there is time: the answers can't be trivial.

- Did the school's computers come through official channels, or did someone bring them from abroad?
- What did the author learn from each hero, or feel when they saw their work? Who are the others?
- Which screen from those films or series would the author most like to recreate in the engine?
- Did making Outpost and Racing change how the author sees the engine?
- What was confusing on the way from OpenGL to Vulkan? When did the way the CPU and the GPU work together become clear? Which bug
  taught the most? Which part of the engine makes the author proudest?

## 6. Sources, ideas and things to check

### Sources

- [Scans of the Yugoslav computer magazines](https://retrospec.elite.org/users/tomcat/yu/revije.php) (found by the author), with a
  [full-text search](https://retrospec.elite.org/users/tomcat/yu/mag.php) ("OCR Search"; quotes and + work).
- **The hill**: Računari, October 1985, [pages 47 to 49](https://retrospec.elite.org/users/tomcat/yu/magshow.php?page=47&all=RA_85_10),
  "Grafičko predstavljanje funkcija" by Jovan Skuljan, for the ZX Spectrum. Page 47 has a white wireframe of a single hill on black, page
  49 the BASIC listings. Program 2 (functions of two variables) isn't BASIC alone: it needs 466 bytes of machine code, typed in as hex and
  saved to tape after it. The picture of the hill seems to come from a third program of 14 KB that could only be ordered from the magazine.
  So a guess at why it didn't run: the listing alone could not draw that picture.
- Other candidates: Moj Mikro 12/1985, page 33 ("3 D crtač", Nino Rode, Spectrum), which builds on a program by Aleksandar I. Džunić in
  Svet kompjutera, January 1985 (not looked up).
- The scans themselves are not in this repository, because the magazines own them. Ask before one is printed in the book.

### Ideas

- The wireframe hill is a function of two variables drawn as a grid: the same thing as the engine's terrain (chapter 25), and its path to
  the screen is chapter 17. So the example fits there. Approved by the author.
- Program 2 on page 49 is complete (BASIC and the 466 bytes). It draws z = 2 cos(sqrt(x\*x + y\*y)) on a 20 x 20 grid. The single peak on page
  47 is another function, not given on the pages read: to be found by eye. Run the BASIC version in an emulator before it is printed.
- The Spectrum's screen as an example of a data layout (chapter 5): 256 x 192 pixels, 6,144 bytes of pixels and 768 bytes of colors, one
  byte for each cell of 8 x 8 pixels with two colors. That is why many games were nearly monochrome.

- The Terminator's HUD is text and measurements laid over the picture, in the frame's last pass: the same thing as the engine's F3 overlay and
  a game's HUD (chapter 39). A small HUD in its style could be that chapter's example or exercise.
- The T-1000 on the checkered floor: a perfect metal shows almost nothing but its surroundings, bent by its shape. A chrome figure on such a
  floor would be a good example for chapters 21 (metal), 22 (reflections from an environment map) and 29 (ray traced reflections, which also
  show the floor beside it). Drawn with the engine, not a still from the film, which belongs to its makers.

- Film and game side by side (decided by the author; written on December 25, 2026, in chapter 29): a film may spend minutes or hours on one frame, a game at 120 frames per second has 8.3 ms.
  What the GPUs of today made possible, and which shortcuts a game still takes (few rays per pixel, denoising, light computed in advance).
- How the film studios' techniques came into games (chapters 21 and 22): Disney's material model of 2012 and what game engines made of it, and
  light from photographed surroundings (IBL, Paul Debevec, 1998). Other well-known studios: Weta Digital, Digital Domain,
  Sony Pictures Imageworks.

- For a printed copy, proposed by Claude: numbers for sections and figures ("section 1.2.5", "Figure 1.1"), written by a script and checked by
  `check_book.py`; the exercises' answers at the end of the book; labels wherever a figure is explained by its colors.

### To check before it is printed

- Terminator 2, checked on December 25, 2026 and used in chapter 29 (sources there): reflections from a cube of photographs in RenderMan, no
  ray tracing, one night for the shot of the floor, about 50 shots in about six months, stickers on the hospital floor. **Not found**: a
  reliable time per frame. From the same sources, not in the book: about a million dollars' worth of computers was bought for the film.
- Revenue in 2025, checked on December 25, 2026 and used in chapter 49 (sources there): games $201.6 billion, cinema tickets $33.55 billion,
  recorded music $31.7 billion. Conditions: without video streaming, television and concerts; the music figure is wholesale; $113.3 billion of the
  games' money is mobile.
- The film studios' techniques: Debevec 1998, Disney 2012 and Epic 2013 were checked and are in chapter 29. Which studio did what first was not.
- From Claude's memory: the program text in the Terminator's view in the first film (1984) is said to be 6502 assembly code from an Apple II
  magazine. If so, it fits the story of the listing typed in from Računari.
- From Claude's memory: the wireframe Death Star briefing in Star Wars (1977, Larry Cuba) and the wireframe terrain on the landing displays
  in Alien (1979) were real computer graphics; Max Headroom was an actor in makeup; the Galaksija was a build-it-yourself computer
  published in a magazine around the turn of 1983 and 1984.
- The years of Carmack's, Romero's and Sweeney's games (Doom 1993, Quake 1996, ZZT 1991, Unreal 1998). Dejan Ristanović's exact role at
  each magazine (editor, or author and contributor).
- Yugoslavia's import rules of the time (a limit on the value, or a ban?). Why Antonić made the Galaksija (the import rules, or also the
  technical challenge?). Indiana Jones and the Last Crusade on the Spectrum (1989?).
- The exact words of the quotation from Blade Runner (1982), and the year of Terminator 2 (1991).
- Triangle examples, counted on December 25, 2026 (lines in the file): Vulkan Tutorial 902, Sascha Willems 1291, learnopengl.com 182 with
  shaders. 10 to 20 lines are enough only with OpenGL's old immediate mode.
- "3D Game Development with LWJGL 3" is by Antonio Hernandez Bejarano, who also has a book on Vulkan. Brendan Galea's series has 31 parts
  by one listing (github.com/blurrypiano/littleVulkanEngine).
- Advanced Vulkan material does exist (its contents not read): "Mastering Graphics Programming with Vulkan" (Packt) and Khronos' tutorial
  "Building a Simple Game Engine" (2026). So the book should say "I found little", not "there is none".
