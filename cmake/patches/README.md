# Patches of the downloaded libraries

The patches here are applied to the sources that CMake downloads, by the `PATCH_COMMAND` of the library in
[../dependencies.cmake](../dependencies.cmake), which runs [../apply_patch.cmake](../apply_patch.cmake). A patch is
for a bug of a library that the game can't work around in its own code, and is dropped once a release of the library
fixes it. After a change to a library's version, check that its patches still apply (configuring fails otherwise) and
are still needed.

To write a patch, edit the sources in `build/_deps/NAME-src`, save `git diff` from there as a file here, and add it to
the library's `PATCH_COMMAND`. A build directory that has the library's sources applies a new patch when it is
configured again, but not a change to a patch that it already applied: delete `build/_deps/NAME-src` and
`build/_deps/NAME-subbuild` then.

## sdl3-audio-handle-reuse.patch

For SDL 3.4.16; not fixed in 3.4.22 or on SDL's `main` branch as of December 2026.

SDL's audio backends name each device with a handle, which for PipeWire is the id of the device's node. When a device
is removed, SDL only marks it as disconnected (a "zombie") and leaves the rest to the main thread, so the device stays
in SDL's table for a while, and for as long as it is open. PipeWire gives the id of a removed node to the next new
node at once, so SDL adds a device whose handle is still in the table. Plugging in headphones does it on sound cards
whose speaker and headphones are separate devices: the speaker's node goes and the node of the headphones comes. Then:

- A debug build of SDL stops in an assertion:
  `Assertion failure at SDL_AddAudioDevice (SDL_audio.c:700): 'SDL_FindPhysicalAudioDeviceByHandle(handle) == NULL'`.
- A release build has two devices with one handle, and a later lookup by the handle, e.g. of the new default device,
  may give the removed one.

The patch makes the lookup by handle skip the disconnected devices, which no backend needs to find again.

There is no automated test, since it needs a running PipeWire. To check by hand, run a program that opens the default
audio device with SDL and handles its events, and meanwhile make and remove PipeWire sinks one right after another,
which get the same id (`pw-dump` shows it):

```sh
pw-cli create-node adapter '{ factory.name=support.null-audio-sink node.name=test-1 node.description="Test 1"
    media.class=Audio/Sink object.linger=true audio.position=[FL FR] }'
pw-cli destroy ID_OF_TEST_1; pw-cli create-node adapter '{ ... node.name=test-2 ... }'
pw-cli destroy ID_OF_TEST_2
```

Without the patch, the assertion fails for some of the sinks made right after a removal (for 2 of 3 when tried).
