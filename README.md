# SenkaBanren

SenkaBanren is a text adventure told through cinematic 3D scenes.

## Getting started

Install Git LFS and clone the project with its plugins.

```sh
git lfs install
git clone --recurse-submodules https://github.com/Fatalitaya/SenkaBanren.git
cd SenkaBanren
git lfs pull
```

For an existing checkout, run `git submodule update --init --recursive` after pulling changes. The project pins [Tonemapper Switcher](https://github.com/Fatalitaya/TonemapperSwitcher) at `Plugins/TonemapperSwithcer`. Keep this spelling to match the Unreal plugin descriptor.

Associate `SenkaBanren.uproject` with your Unreal Engine 5.9 build, generate project files and build `SenkaBanrenEditor` for Win64 Development. Open `/Game/SenkaBanren/Demo/Lvl_LastLight` and press Play to try the [AdventureToolkit](Plugins/AdventureToolkit/README.md) dialogue demo.
