# Models

Models of our own, which the game draws beside the disc's. Only new things go here: the disc's own
models are never edited or replaced.

- `carrot_rifle.glb`: the carrot sniper rifle (ROADMAP GPM8). `tools/carrot_rifle.py` makes it.
- `kar98k_sights.glb`: the sights on the player's Kar98k (GPM9), whose model is the enemies', from the
  disc. `tools/kar98k_sights.py` makes it.
- `kar98k.glb` isn't there, but if you add one, with the joints `Weapon` and `Bolt_03`, the game uses it
  for the whole rifle, and the sights above aren't drawn.

The game reads a model again as each stage starts, so a changed file shows from the next stage or
restart. If it can't use one, the gun isn't handed out and the log says why.

## Changing one in Blender

1. **Import** the `.glb` (File, Import, glTF 2.0).
2. **Leave the top objects' names alone.** They're the joints the game moves: `Weapon` is the gun and
   `Bolt_03` its bolt. Anything else has to be under one of them, or joined into it.
3. **Keep to Blender's axes and meters:** the barrel along +Y and up along +Z, from where `Weapon`
   stands. Move and scale what's under a joint, not the joint. If you scaled one, apply it (Object,
   Apply, Scale).
4. **Materials:** a base color, or one picture as the base color. The game reads nothing else of
   them. Make colors about half as bright as they should look, since the game lights what the player
   holds twice over.
5. **Export** over the file (File, Export, glTF 2.0), as **glTF Binary**, with **Normals** and
   **UVs** on and **Compression** off. No armatures or shape keys.
6. **Check it,** from the project's folder:

   ```sh
   python3 tools/models.py check content/models/carrot_rifle.glb
   ```

`python3 tools/carrot_rifle.py` puts the script's own carrot back, over any changes.

What a file has to be is in `platform/src/model_file.h`. How it works, and how to add another gun, is
in [docs/architecture/0014-new-models.md](../../docs/architecture/0014-new-models.md).
